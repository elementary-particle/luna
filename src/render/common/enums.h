#ifndef LUNA_RENDER_COMMON_ENUMS_H
#define LUNA_RENDER_COMMON_ENUMS_H

#include <cstdint>

namespace luna::backend {

enum class PaintStyle : uint32_t {
  kFill,
  kStroke,
};

enum class ImageSamplingMode : uint32_t {
  kNearest = 0,
  kLinear = 1,
  kCubic = 2,
};

} // namespace luna::backend

#endif
