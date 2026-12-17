#ifndef LUNA_PLATFORM_WINDOW_H
#define LUNA_PLATFORM_WINDOW_H

#include <SDL3/SDL_video.h>

#include <cstdint>

namespace luna {

struct WindowState {
  SDL_Window *handle = nullptr;
  int pixel_width = 0;
  int pixel_height = 0;
  float pixel_density = 1.0f;
  bool drawable = false;
  uint64_t revision = 0;
};

} // namespace luna

#endif
