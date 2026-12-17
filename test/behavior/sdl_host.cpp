#include "platform/sdl_host.h"
#include "input/input_system.h"

#include <cassert>
#include <chrono>
#include <thread>

namespace {

void CheckWindowAndDispatch() {
  luna::SdlHost host;
  const auto &window = host.window();
  luna::InputSystem input(window);
  int forwarded = 0;
  assert(host.Init(SDL_WINDOW_HIDDEN, [&](const SDL_Event &event) {
    ++forwarded;
    input.HandleEvent(event);
  }));
  assert(!SDL_GetHintBoolean(SDL_HINT_TOUCH_MOUSE_EVENTS, true));
  assert(!SDL_GetHintBoolean(SDL_HINT_MOUSE_TOUCH_EVENTS, true));
  assert(window.handle);
  assert(SDL_GetWindowFlags(window.handle) & SDL_WINDOW_HIDDEN);
  assert(SDL_GetWindowFlags(window.handle) & SDL_WINDOW_RESIZABLE);
  assert(window.pixel_width > 0 && window.pixel_height > 0);
  assert(window.pixel_density > 0 && host.DisplayInterval() > 0);
  host.PumpEvents();
  input.ClearEvents();

  const auto revision = window.revision;
  assert(SDL_SetWindowSize(window.handle, 640, 360));
  assert(SDL_SyncWindow(window.handle));
  int width = 0, height = 0;
  assert(SDL_GetWindowSizeInPixels(window.handle, &width, &height));
  SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
  SDL_Event changed{};
  changed.type = SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;
  changed.window.windowID = SDL_GetWindowID(window.handle);
  assert(SDL_PushEvent(&changed));
  SDL_Event touch{};
  touch.type = SDL_EVENT_FINGER_DOWN;
  touch.tfinger.windowID = changed.window.windowID;
  touch.tfinger.x = 0.5f;
  touch.tfinger.y = 0.25f;
  assert(SDL_PushEvent(&touch));
  host.PumpEvents();
  assert(window.revision > revision);
  assert(window.pixel_width == width && window.pixel_height == height);
  assert(input.events().size() == 2);
  assert(input.events()[0].type == "window_changed");
  assert(input.events()[1].type == "finger_down");
  assert(input.events()[1].x == width * 0.5);
  assert(input.events()[1].y == height * 0.25);
  input.ClearEvents();

  const auto resized = window.revision;
  assert(SDL_PushEvent(&changed));
  host.WaitForEvent(std::chrono::steady_clock::time_point::max());
  assert(window.revision == resized);
  assert(input.events().size() == 1);
  assert(input.events().front().type == "window_changed");
  input.ClearEvents();

  forwarded = 0;
  std::thread worker([&] { host.Wake(); });
  worker.join();
  SDL_Event quit{};
  quit.type = SDL_EVENT_QUIT;
  assert(SDL_PushEvent(&quit));
  host.WaitForEvent(std::chrono::steady_clock::time_point::max());
  assert(forwarded == 0 && !input.HasEvents());
  host.WaitForEvent(std::chrono::steady_clock::now() + std::chrono::seconds(1));
  assert(forwarded == 1 && input.events().size() == 1);
  assert(input.events().front().type == "quit");
}

} // namespace

int main() {
  CheckWindowAndDispatch();
  assert(SDL_WasInit(0) == 0);
}
