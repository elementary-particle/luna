#ifndef LUNA_PLATFORM_SDL_HOST_H
#define LUNA_PLATFORM_SDL_HOST_H

#include <SDL3/SDL_events.h>

#include <chrono>
#include <functional>

#include "platform/window.h"

namespace luna {

class SdlHost {
public:
  using EventHandler = std::function<void(const SDL_Event &)>;

  SdlHost() = default;
  SdlHost(const SdlHost &) = delete;
  SdlHost &operator=(const SdlHost &) = delete;
  ~SdlHost();

  bool Init(SDL_WindowFlags flags, EventHandler handle_event);
  const WindowState &window() const { return window_; }
  double DisplayInterval() const;
  void PumpEvents();
  void WaitForEvent(std::chrono::steady_clock::time_point deadline);
  void Wake() const;

private:
  void DispatchEvent(const SDL_Event &event);
  bool RefreshMetrics();

  WindowState window_;
  EventHandler handle_event_;
  Uint32 wake_event_ = 0;
  bool initialized_ = false;
};

} // namespace luna

#endif
