#include "platform/sdl_host.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "log.h"

namespace luna {

SdlHost::~SdlHost() {
  if (window_.handle)
    SDL_DestroyWindow(window_.handle);
  if (initialized_)
    SDL_Quit();
}

bool SdlHost::Init(SDL_WindowFlags flags, EventHandler handle_event) {
  if (!SDL_SetHintWithPriority(
          SDL_HINT_TOUCH_MOUSE_EVENTS, "0", SDL_HINT_OVERRIDE) ||
      !SDL_SetHintWithPriority(
          SDL_HINT_MOUSE_TOUCH_EVENTS, "0", SDL_HINT_OVERRIDE)) {
    log::Error("platform", "cannot disable touch and mouse emulation: {}",
        SDL_GetError());
    return false;
  }
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS |
          SDL_INIT_GAMEPAD | SDL_INIT_SENSOR)) {
    log::Error("platform", "SDL_Init failed: {}", SDL_GetError());
    return false;
  }
  initialized_ = true;
  wake_event_ = SDL_RegisterEvents(1);
  if (!wake_event_) {
    log::Error("platform", "SDL_RegisterEvents failed: {}", SDL_GetError());
    return false;
  }
  handle_event_ = std::move(handle_event);
  window_.handle = SDL_CreateWindow("Luna", 1280, 720,
      SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE | flags);
  if (!window_.handle) {
    log::Error("platform", "SDL_CreateWindow failed: {}", SDL_GetError());
    return false;
  }
  if (!RefreshMetrics()) {
    log::Error(
        "platform", "cannot get initial window dimensions: {}", SDL_GetError());
    return false;
  }
  return true;
}

bool SdlHost::RefreshMetrics() {
  int width = 0;
  int height = 0;
  if (!SDL_GetWindowSizeInPixels(window_.handle, &width, &height) ||
      width <= 0 || height <= 0) {
    window_.drawable = false;
    return false;
  }

  window_.drawable =
      (SDL_GetWindowFlags(window_.handle) & SDL_WINDOW_MINIMIZED) == 0;
  const float density = SDL_GetWindowPixelDensity(window_.handle);
  const float scale = density > 0 ? density : 1.0f;
  if (window_.pixel_width != width || window_.pixel_height != height ||
      window_.pixel_density != scale)
    ++window_.revision;
  window_.pixel_width = width;
  window_.pixel_height = height;
  window_.pixel_density = scale;
  return true;
}

// Nominal refresh period; this is not compositor presentation feedback.
double SdlHost::DisplayInterval() const {
  const auto display = SDL_GetDisplayForWindow(window_.handle);
  const auto *mode = display ? SDL_GetCurrentDisplayMode(display) : nullptr;
  return mode && mode->refresh_rate > 0 ? 1.0 / mode->refresh_rate : 1.0 / 60.0;
}

void SdlHost::DispatchEvent(const SDL_Event &event) {
  if (event.type == wake_event_)
    return;
  switch (event.type) {
  case SDL_EVENT_WINDOW_RESIZED:
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
  case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
  case SDL_EVENT_WINDOW_MINIMIZED:
  case SDL_EVENT_WINDOW_RESTORED:
  case SDL_EVENT_DID_ENTER_FOREGROUND:
    RefreshMetrics();
    break;
  default:
    break;
  }
  handle_event_(event);
}

void SdlHost::PumpEvents() {
  SDL_Event event;
  while (SDL_PollEvent(&event))
    DispatchEvent(event);
  RefreshMetrics();
}

void SdlHost::WaitForEvent(std::chrono::steady_clock::time_point deadline) {
  using FrameClock = std::chrono::steady_clock;
  using Seconds = std::chrono::duration<double>;
  // A queued wake event closes the race between checking work and sleeping.
  SDL_Event event{};
  bool received = false;
  if (deadline == FrameClock::time_point::max()) {
    received = SDL_WaitEvent(&event);
  } else {
    const double ms =
        std::ceil(Seconds(deadline - FrameClock::now()).count() * 1000);
    if (ms > 0)
      received = SDL_WaitEventTimeout(&event,
          static_cast<Sint32>(
              std::min(ms, double(std::numeric_limits<Sint32>::max()))));
  }
  if (received)
    DispatchEvent(event);
}

void SdlHost::Wake() const {
  SDL_Event event{};
  event.type = wake_event_;
  SDL_PushEvent(&event);
}

} // namespace luna
