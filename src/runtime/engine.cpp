#include "runtime/engine.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

#include <SDL3/SDL_thread.h>
#include <tracy/Tracy.hpp>
#include <tracy/TracyLua.hpp>

#include "content/lua_fs.h"
#include "input/lua_input.h"
#include "log.h"
#include "lua/util.h"
#include "net/lua_http.h"
#include "render/renderer_factory.h"

namespace luna {

namespace {

using FrameClock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;

FrameClock::duration ToClockDuration(Seconds duration) {
  return std::chrono::duration_cast<FrameClock::duration>(duration);
}

Seconds ToSeconds(FrameClock::duration duration) {
  return std::chrono::duration_cast<Seconds>(duration);
}

} // namespace

Engine::Engine(std::filesystem::path root, std::string game_id)
    : renderer_(MakeRendererBackend()),
      storage_(root.string(), "", std::move(game_id)) {}

Engine::Engine(std::shared_ptr<file::FileSource> source, std::string game_id,
    std::shared_ptr<file::FileSource> mount_source)
    : renderer_(MakeRendererBackend()),
      storage_(
          std::move(source), "", std::move(game_id), std::move(mount_source)) {}

bool Engine::Init() {
  log::Info("engine", "initializing");

  if (!renderer_)
    return false;
  if (!host_.Init(renderer_->WindowFlags(),
          [this](const SDL_Event &event) { input_.HandleEvent(event); })) {
    log::Error("engine", "SDL host initialization failed");
    return false;
  }
  input_.RefreshGamepads();
  worker_pool_.on_completion = [this] { host_.Wake(); };
  // SDL cannot release its thread-local error buffers on std::thread exit.
  worker_pool_.Start(SDL_CleanupTLS);
  http_.on_completion = [this] { host_.Wake(); };
  http_.on_thread_exit = SDL_CleanupTLS;
  log::Debug("engine", "worker pool started");

  if (!renderer_->Init(host_.window())) {
    log::Error("engine", "renderer initialization failed");
    return false;
  }
  if (!mixer_.Init()) {
    log::Error("engine", "mixer initialization failed");
    return false;
  }

  if (!InitLua()) {
    log::Error("engine", "lua initialization failed");
    return false;
  }

  log::Info("engine", "initialized successfully");
  return true;
}

Engine::~Engine() {
  scheduler_.Shutdown();
  http_.Shutdown();
  worker_pool_.Shutdown();
  worker_pool_.on_completion = {};
  promises_.Shutdown();

  if (renderer_) {
    renderer_->ReleaseLua(L_);
  }
  mixer_.ReleaseLua(L_);
  if (L_) {
    lua_close(std::exchange(L_, nullptr));
  }

  mixer_.Fini();

  if (renderer_) {
    renderer_->Fini();
  }
}

bool Engine::InitLua() {
  L_ = luaL_newstate();
  if (!L_) {
    log::Error("engine", "luaL_newstate returned null");
    return false;
  }
  scheduler_.Init(L_, [this] { host_.Wake(); });
  luaL_openlibs(L_);
#if defined(__ANDROID__) && defined(__aarch64__)
  // Small executable mappings can exhaust the reachable address range even
  // below LuaJIT's cache limit, causing repeated flush/recompile cycles.
  // Use larger blocks to reduce executable-memory allocation attempts.
  // https://github.com/LuaJIT/LuaJIT/issues/1446
  lua_getglobal(L_, "jit");
  lua_getfield(L_, -1, "opt");
  lua_getfield(L_, -1, "start");
  lua_pushliteral(L_, "sizemcode=1024");
  if (lua_pcall(L_, 1, 0, 0) != 0) {
    log::Error(
        "engine", "failed to configure LuaJIT: {}", lua_tostring(L_, -1));
    lua_pop(L_, 3);
    return false;
  }
  lua_pop(L_, 2);
#endif
  lua_fs::BindSearcher(L_, storage_);

  lua_getfield(L_, LUA_REGISTRYINDEX, "_PRELOAD");
  lua::PushFunction(L_, [this](lua_State *L) {
    BindLua(L);
    return 1;
  });
  lua_setfield(L_, -2, "luna");
  lua_pop(L_, 1);

  return true;
}

void Engine::BindLua(lua_State *L) {
  lua_newtable(L);
  scheduler_.BindLua(L);
  promises_.BindLua(L);
  lua_http::Bind(L, http_, promises_);

  lua::PushFunction(L, [this](lua_State *L) {
    if (lua_gettop(L) != 1 || !app_frame_active_ ||
        !renderer_->IsFrameCanvas(L, 1))
      return luaL_error(L, "present: expected the currently acquired frame");
    app_frame_active_ = false;
    if (!renderer_->EndFrame())
      return luaL_error(L, "present: %s", renderer_->GetFatalError().c_str());
    return 0;
  });
  lua_setfield(L, -2, "present");

  lua::PushFunction(L, [this](lua_State *L) {
    if (!scheduler_.IsTask(L))
      return luaL_error(L, "acquire_frame: call inside a Luna task");
    if (app_frame_active_)
      return luaL_error(L, "acquire_frame: a frame is already acquired");
    host_.PumpEvents();
    switch (renderer_->AcquireFrame(L)) {
    case AcquireResult::Ready:
      app_frame_active_ = true;
      renderer_->PushFrameCanvas(L);
      break;
    case AcquireResult::Unavailable:
      lua_pushnil(L);
      break;
    case AcquireResult::Failed:
      return luaL_error(
          L, "acquire_frame: %s", renderer_->GetFatalError().c_str());
    }
    return 1;
  });
  lua_setfield(L, -2, "acquire_frame");

  lua::PushFunction(L, [this](lua_State *L) {
    lua_pushinteger(L, host_.window().pixel_width);
    lua_pushinteger(L, host_.window().pixel_height);
    return 2;
  });
  lua_setfield(L, -2, "window_size");

  Scheduler::PushEvent(L, display_event_);
  lua_setfield(L, -2, "display_event");
  lua::PushFunction(L, [this](lua_State *L) {
    // Return scalars so per-frame queries need no Lua table allocations.
    const auto &timing = display_clock_.timing();
    lua_pushnumber(L, timing.target);
    lua_pushnumber(L, timing.interval);
    lua_pushnumber(L, timing.sequence);
    lua_pushnumber(L, timing.skipped);
    lua_pushnumber(L, timing.observed);
    return 5;
  });
  lua_setfield(L, -2, "display_timing");

  Scheduler::PushEvent(L, input_event_);
  lua_setfield(L, -2, "input_event");

  lua_newtable(L);
  lua::PushFunction(L, [this](lua_State *L) {
    return promises_.Submit(L, renderer_->MakeLoadImageJob());
  });
  lua_setfield(L, -2, "image");
  lua::PushFunction(L, [this](lua_State *L) {
    return promises_.Submit(L, renderer_->MakeLoadFontfaceJob());
  });
  lua_setfield(L, -2, "font");
  lua::PushFunction(L, [this](lua_State *L) {
    return promises_.Submit(L, mixer_.MakeLoadAudioJob());
  });
  lua_setfield(L, -2, "audio");
  lua_setfield(L, -2, "assets");

#if defined(TRACY_ENABLE)
  lua_newtable(L);
  lua_pushcfunction(L, tracy::detail::LuaZoneBeginN);
  lua_setfield(L, -2, "begin_zone");
  lua_pushcfunction(L, tracy::detail::LuaZoneEnd);
  lua_setfield(L, -2, "end_zone");
  lua_setfield(L, -2, "tracy");
#endif

  renderer_->BindLua(L);
  lua_input::Bind(L, input_);
  mixer_.BindLua(L);
  lua_fs::Bind(
      L, storage_, [this](lua_State *L, std::unique_ptr<AsyncJob> job) {
        return promises_.Submit(L, std::move(job));
      });
}

bool Engine::CallLuaMain(std::string_view entry_path) {
  file::MappedFile entry;
  file::FileStatus status = storage_.files().MapFile(entry_path, &entry);
  if (!status) {
    const std::string resolved_entry =
        status.path().empty() ? std::string(entry_path) : status.path();
    log::Error("engine", "failed to load Lua entry '{}' from VFS: {}",
        resolved_entry, status.message());
    return false;
  }

  const std::string resolved_entry = entry.info().path;
  const std::string chunk_name = "@" + resolved_entry;
  const char *chunk_data =
      entry.empty() ? "" : reinterpret_cast<const char *>(entry.data());

  log::Info("engine", "loading Lua entry '{}' from VFS", resolved_entry);
  if (luaL_loadbuffer(L_, chunk_data, static_cast<size_t>(entry.size()),
          chunk_name.c_str()) != 0) {
    log::Error("engine", "Lua error while loading '{}': {}", resolved_entry,
        lua_tostring(L_, -1));
    lua_pop(L_, 1);
    return false;
  }
  if (lua_pcall(L_, 0, LUA_MULTRET, 0) != 0) {
    log::Error("engine", "Lua error while loading '{}': {}", resolved_entry,
        lua_tostring(L_, -1));
    lua_pop(L_, 1);
    return false;
  }
  log::Info("engine", "Lua entry '{}' loaded successfully", resolved_entry);
  return true;
}

bool Engine::Run(std::string_view entry_path) {
  if (entry_path.empty())
    entry_path = storage_.Entry();
  if (!CallLuaMain(entry_path)) {
    scheduler_.CancelAll();
    return false;
  }

  log::Info("engine", "entering main loop");
  bool script_failed = false;
  auto last = FrameClock::now();
  while (scheduler_.HasTasks()) {
    host_.PumpEvents();
    if (!renderer_->Poll())
      break;
    const auto now = FrameClock::now();
    const auto elapsed = ToSeconds(now - last);
    scheduler_.AdvanceTime(elapsed);
    last = now;
    promises_.Drain(L_);
    lua_http::Drain(L_, http_, promises_);
    scheduler_.SignalExpiredTimers();
    if (input_.HasEvents())
      scheduler_.SignalEvent(input_event_);
    if (display_clock_.Deadline() && DisplaySubscribed() &&
        display_clock_.Poll(scheduler_.Now(), host_.DisplayInterval())) {
      ZoneScopedN("DisplaySignal");
      scheduler_.SignalEvent(display_event_);
    }
    auto error = scheduler_.RunReady([this]() -> const char * {
      return app_frame_active_
          ? "acquired frame must be presented before yielding or returning"
          : nullptr;
    });
    if (error) {
      log::Error("engine", "coroutine error:\n{}", *error);
      script_failed = true;
      break;
    }
    if (!renderer_->FlushWork())
      break;
    if (!scheduler_.HasTasks())
      break;
    WaitForWork(last);
  }

  scheduler_.CancelAll();
  display_clock_.Unsubscribe();
  log::Info("engine", "main loop exited");
  return !script_failed && !renderer_->HasFatalError();
}

bool Engine::HasPendingWork() {
  return scheduler_.HasReadyTasks() || worker_pool_.HasCompletions() ||
      http_.HasCompletions() ||
      (input_.HasEvents() && scheduler_.HasWaiters(input_event_));
}

void Engine::WaitForWork(FrameClock::time_point last) {
  // If a script is in a long runnable loop and never reaches the idle wait,
  // still make bounded progress on native-allocation debt. This is a
  // memory-pressure safety valve, not the normal scheduling path.
  constexpr double kNativeGCHighWater = 32.0 * 1024.0 * 1024.0;
  constexpr double kNativeGCFallbackBudgetMs = 0.25;
  if (lua::NativeGCDebt(L_) >= kNativeGCHighWater) {
    ZoneScopedN("Lua GC");
    lua::StepNativeGC(L_, kNativeGCFallbackBudgetMs);
  }

  // Arm newly subscribed display waiters after scripts have yielded. No
  // subscription means no refresh timer or background refresh wakeups.
  if (!DisplaySubscribed()) {
    display_clock_.Unsubscribe();
  } else if (!display_clock_.Deadline()) {
    display_clock_.Subscribe(
        scheduler_.Now() + ToSeconds(FrameClock::now() - last),
        host_.DisplayInterval());
  }
  auto deadline = FrameClock::time_point::max();
  if (auto display = display_clock_.Deadline())
    deadline = last + ToClockDuration(*display - scheduler_.Now());
  if (auto timer = scheduler_.NextDeadline())
    deadline =
        std::min(deadline, last + ToClockDuration(*timer - scheduler_.Now()));
  // Frame acquisition pumps platform events too. Recheck completions/input in
  // case it consumed a wake after the dispatch at the start of this turn.
  if (HasPendingWork())
    return;
  // We are about to sleep. Spend only a fraction of the remaining slack on
  // native-allocation GC, and carry any debt into later idle points. If the
  // frame is already late, skip the step entirely.
  double gc_budget_ms = 1.0;
  if (deadline != FrameClock::time_point::max()) {
    const double slack_ms =
        std::chrono::duration<double, std::milli>(deadline - FrameClock::now())
            .count();
    gc_budget_ms = std::clamp(slack_ms * 0.25, 0.0, 1.0);
  }
  if (gc_budget_ms >= 0.25) {
    ZoneScopedN("Lua GC");
    lua::StepNativeGC(L_, gc_budget_ms);
    // A completion or input wake may have arrived while the collector ran.
    if (HasPendingWork())
      return;
  }
  ZoneScopedN("EventWait");
  host_.WaitForEvent(deadline);
}

bool Engine::DisplaySubscribed() const {
  return scheduler_.HasWaiters(display_event_) &&
      !renderer_->PresentationSuspended();
}

} // namespace luna
