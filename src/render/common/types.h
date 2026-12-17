#ifndef LUNA_RENDER_COMMON_TYPES_H
#define LUNA_RENDER_COMMON_TYPES_H

#include <array>
#include <cstddef>
#include <vector>

namespace luna::backend {

struct TextMetrics {
  double advance_width = 0;
  double bounds_x = 0;
  double bounds_y = 0;
  double bounds_w = 0;
  double bounds_h = 0;
  double ascent = 0;
  double descent = 0;
  double leading = 0;
  double line_height = 0;
};

struct ParagraphLineMetrics {
  std::size_t start_index = 0;
  std::size_t end_index = 0;
  double ascent = 0;
  double descent = 0;
  double height = 0;
  double width = 0;
  double left = 0;
  double baseline = 0;
};

struct ParagraphMetrics {
  double width = 0;
  double height = 0;
  double longest_line = 0;
  double min_intrinsic_width = 0;
  double max_intrinsic_width = 0;
  double alphabetic_baseline = 0;
  double ideographic_baseline = 0;
  bool did_exceed_max_lines = false;
  std::size_t line_count = 0;
  double line_height = 0;
  std::vector<ParagraphLineMetrics> lines;
};

// Matrices operate on straight RGBA in the surface's encoded color space.
struct PixelFilter {
  static constexpr const char *MT = "luna.PixelFilter";
  std::array<float, 20> matrix{
      1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0};
};

enum class FilterKind { Blur, Convolution, Erode, Dilate, Displacement };

enum class FilterEdge { Transparent, Clamp, Wrap };

struct ImageFilterSpec {
  FilterKind kind = FilterKind::Blur;
  FilterEdge edge = FilterEdge::Transparent;
  float sigma_x = 0, sigma_y = 0, scale = 0, divisor = 1, bias = 0;
  int width = 1, height = 1, target_x = 0, target_y = 0;
  int radius_x = 0, radius_y = 0, x_channel = 3, y_channel = 3;
  bool preserve_alpha = false;
  std::vector<float> kernel;
};

template <class Image> struct ImageFilter : ImageFilterSpec {
  static constexpr const char *MT = "luna.ImageFilter";
  Image map;
};

} // namespace luna::backend

#endif
