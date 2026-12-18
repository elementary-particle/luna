#include "runtime/promise.h"

#include <exception>
#include <utility>
#include <vector>

#include "content/lua_fs.h"
#include "log.h"
#include "lua/util.h"
#include "runtime/scheduler.h"

namespace luna {

struct PromiseRegistry::PromiseState {
  enum class Settlement {
    PENDING = 0,
    FULFILLED,
    REJECTED,
  };

  lua_State *owner = nullptr;
  Settlement settlement = Settlement::PENDING;
  Scheduler::Event event;
  std::function<void()> cancel;
  std::vector<int> result_refs;

  ~PromiseState();
};

struct PromiseRegistry::LPromise {
  static constexpr const char *MT = "luna.Promise";
  std::shared_ptr<PromiseState> state;
};

PromiseRegistry::PromiseState::~PromiseState() {
  if (!owner) {
    return;
  }
  for (int ref : result_refs) {
    luaL_unref(owner, LUA_REGISTRYINDEX, ref);
  }
  result_refs.clear();
}

void PromiseRegistry::BindLua(lua_State *L) {
  if (lua::NewType<LPromise>(L)) {
    lua_pushcfunction(L, &PromiseRegistry::L_PromiseCancel);
    lua_setfield(L, -2, "cancel");
    lua_pushcfunction(L, &PromiseRegistry::L_PromisePoll);
    lua_setfield(L, -2, "poll");
    lua_pushcfunction(L, &PromiseRegistry::L_PromiseResult);
    lua_setfield(L, -2, "result");
    lua_pushcfunction(L, &PromiseRegistry::L_PromiseEvent);
    lua_setfield(L, -2, "event");
  }
  lua_pop(L, 1);

  // Lua owns the yield boundary; C functions must not yield across C++ frames.
  static constexpr const char *await_source =
      "local luna = ...; return function(future) "
      "while not future:poll() do luna.wait(future:event()) end "
      "return future:result() end";
  if (luaL_loadstring(L, await_source) != 0)
    lua_error(L);
  lua_pushvalue(L, -2);
  lua_call(L, 1, 1);
  lua_setfield(L, -2, "await");
}

int PromiseRegistry::Submit(lua_State *L, std::unique_ptr<AsyncJob> job) {
  if (closed_) {
    job.reset();
    return luaL_error(L, "async job: engine is shutting down");
  }
  // Keep ownership outside Lua's protected call so argument errors cannot
  // leak a partially captured job on platforms using longjmp.
  const int arguments = lua_gettop(L);
  lua_pushlightuserdata(L, job.get());
  lua_pushcclosure(
      L,
      [](lua_State *L) {
        auto *job =
            static_cast<AsyncJob *>(lua_touserdata(L, lua_upvalueindex(1)));
        job->Invoke(L);
        return 0;
      },
      1);
  for (int i = 1; i <= arguments; ++i)
    lua_pushvalue(L, i);
  if (lua_pcall(L, arguments, 0, 0) != 0) {
    job.reset();
    return lua_error(L);
  }

  PushPending(L, workers_.EnqueueJob(std::move(job)), {});
  return 1;
}

void PromiseRegistry::PushPending(
    lua_State *L, PromiseId id, std::function<void()> cancel) {
  auto promise = std::make_shared<PromiseState>();
  promise->event = Scheduler::CreateEvent();
  promise->cancel = std::move(cancel);
  pending_[id] = promise;
  lua::New<LPromise>(L, promise);
}

PromiseId PromiseRegistry::Create(lua_State *L, std::function<void()> cancel) {
  if (closed_) {
    cancel = {};
    luaL_error(L, "async job: engine is shutting down");
  }
  const PromiseId id = workers_.ReserveId();
  PushPending(L, id, std::move(cancel));
  return id;
}

void PromiseRegistry::Settle(
    lua_State *owner, PromiseId id, int count, bool success) {
  auto entry = pending_.extract(id);
  if (entry.empty()) {
    lua_pop(owner, count);
    return;
  }
  auto &promise = entry.mapped();
  // An immediate rejection may be published on a short-lived coroutine.
  promise->owner = scheduler_.Owner();
  promise->cancel = {};
  const int first = lua_gettop(owner) - count + 1;
  for (int i = 0; i < count; ++i) {
    lua_pushvalue(owner, first + i);
    promise->result_refs.push_back(luaL_ref(owner, LUA_REGISTRYINDEX));
  }
  lua_pop(owner, count);
  promise->settlement = success ? PromiseState::Settlement::FULFILLED
                                : PromiseState::Settlement::REJECTED;
  scheduler_.SignalEvent(promise->event);
}

void PromiseRegistry::Drain(lua_State *owner) {
  for (auto &[id, job] : workers_.DrainCompletions()) {
    const int top = lua_gettop(owner);
    int count = 0;
    if (!job->Rejected()) {
      try {
        count = job->Finish(owner);
      } catch (const std::exception &ex) {
        job->Fail(ex.what());
      }
    }
    const bool success = !job->Rejected();
    if (!success) {
      lua_settop(owner, top);
      const auto &error = job->GetError();
      if (error.code() == file::FileStatusCode::kNotFound)
        log::Debug("engine", "async job {} rejected: {}", id, error.message());
      else
        log::Warn("engine", "async job {} rejected: {}", id, error.message());
      lua_pushnil(owner);
      lua_fs::PushFileError(owner, error);
      count = 2;
    }
    // Release stream busy flags and resources before signaling waiters.
    job.reset();
    Settle(owner, id, count, success);
    lua_settop(owner, top);
  }
}

void PromiseRegistry::Shutdown() {
  closed_ = true;
  // Unclaimed jobs may own mixer/renderer resources. Release them while those
  // subsystems (and Lua registry references) are still alive.
  workers_.DrainCompletions().clear();
  for (auto &[id, promise] : pending_)
    promise->cancel = {};
  pending_.clear();
}

int PromiseRegistry::L_PromiseCancel(lua_State *L) {
  auto &promise = lua::Check<LPromise>(L, 1)->state;
  auto cancel = std::exchange(promise->cancel, {});
  if (cancel)
    cancel();
  lua_pushboolean(L, bool(cancel));
  return 1;
}

int PromiseRegistry::L_PromisePoll(lua_State *L) {
  LPromise *promise_ud = lua::Check<LPromise>(L, 1);
  std::shared_ptr<PromiseState> &promise = promise_ud->state;

  if (!promise || promise->settlement == PromiseState::Settlement::PENDING) {
    lua_pushboolean(L, 0);
    return 1;
  }

  lua_pushboolean(L, 1);
  lua_pushboolean(
      L, promise->settlement == PromiseState::Settlement::FULFILLED);
  return 2;
}

int PromiseRegistry::L_PromiseResult(lua_State *L) {
  auto &promise = lua::Check<LPromise>(L, 1)->state;
  if (promise->settlement == PromiseState::Settlement::PENDING)
    return luaL_error(L, "future.result: future is not settled");

  for (int ref : promise->result_refs)
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  return static_cast<int>(promise->result_refs.size());
}

int PromiseRegistry::L_PromiseEvent(lua_State *L) {
  LPromise *promise_ud = lua::Check<LPromise>(L, 1);
  std::shared_ptr<PromiseState> &promise = promise_ud->state;
  Scheduler::PushEvent(L, promise->event);
  return 1;
}

} // namespace luna
