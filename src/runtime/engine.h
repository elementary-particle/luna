#ifndef LUNA_ENGINE_H
#define LUNA_ENGINE_H

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "async/worker_pool.h"
#include "audio/mixer.h"
#include "content/game_storage.h"
#include "input/input_system.h"
#include "net/http_client.h"
#include "platform/sdl_host.h"
#include "render/renderer.h"
#include "runtime/display_clock.h"
#include "runtime/promise.h"
#include "runtime/scheduler.h"

namespace luna {

class Engine {
public:
  explicit Engine(std::filesystem::path root = std::filesystem::current_path(),
      std::string game_id = "");
  explicit Engine(std::shared_ptr<file::FileSource> source,
      std::string game_id = "",
      std::shared_ptr<file::FileSource> mount_source = nullptr);
  ~Engine();

  bool Init();
  bool Run(std::string_view entry_path = "");

private:
  SdlHost host_;
  InputSystem input_{host_.window()};
  std::unique_ptr<Renderer> renderer_;
  GameStorage storage_;
  lua_State *L_ = nullptr;
  WorkerPool worker_pool_;
  HttpClient http_;
  Scheduler scheduler_;
  PromiseRegistry promises_{scheduler_, worker_pool_};
  Mixer mixer_{scheduler_};
  DisplayClock display_clock_;
  Scheduler::Event display_event_ = Scheduler::CreateEvent();
  Scheduler::Event input_event_ =
      Scheduler::CreateEvent([this] { return input_.HasEvents(); });
  bool app_frame_active_ = false;

  bool InitLua();
  void BindLua(lua_State *L);
  bool CallLuaMain(std::string_view entry_path);
  bool HasPendingWork();
  void WaitForWork(std::chrono::steady_clock::time_point last);
  bool DisplaySubscribed() const;
};

} // namespace luna

#endif
