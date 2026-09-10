#ifndef LUNA_FILTERS_H
#define LUNA_FILTERS_H
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace luna::backend {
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
namespace filters {
using Pixel = std::array<float, 4>;
inline Pixel Unpack(uint32_t p) {
  return {float((p >> 16) & 255) / 255, float((p >> 8) & 255) / 255,
      float(p & 255) / 255, float(p >> 24) / 255};
}
inline uint32_t Pack(Pixel p) {
  p[3] = std::clamp(p[3], 0.f, 1.f);
  uint32_t a = uint32_t(p[3] * 255 + .5f);
  auto c = [&](int i) {
    return uint32_t(std::clamp(p[i], 0.f, p[3]) * 255 + .5f);
  };
  return a << 24 | c(0) << 16 | c(1) << 8 | c(2);
}
inline Pixel Straight(Pixel p) {
  if (p[3] > 0)
    for (int i = 0; i < 3; ++i)
      p[i] /= p[3];
  return p;
}
inline uint32_t Color(uint32_t p, const PixelFilter &f) {
  const auto c = Straight(Unpack(p));
  Pixel out{};
  for (int i = 0; i < 4; ++i) {
    float v = f.matrix[i * 5 + 4];
    for (int j = 0; j < 4; ++j)
      v += f.matrix[i * 5 + j] * c[j];
    out[i] = std::clamp(v, 0.f, 1.f);
  }
  for (int i = 0; i < 3; ++i)
    out[i] *= out[3];
  return Pack(out);
}
// Compile the common alpha-only matrix once, not once per pixel.
struct ColorKernel {
  PixelFilter filter;
  bool alpha_only = true;
  bool diagonal = true;
  std::vector<uint8_t> channels;
  std::array<uint32_t, 256> alpha{};
  std::array<float, 256> ratio{};
  explicit ColorKernel(const PixelFilter &f) : filter(f) {
    PixelFilter identity;
    for (int i = 0; i < 18; ++i)
      if (f.matrix[i] != identity.matrix[i])
        alpha_only = false;
    for (int i = 0; i < 4; ++i)
      for (int j = 0; j < 4; ++j)
        if (i != j && f.matrix[i * 5 + j] != 0)
          diagonal = false;
    if (alpha_only || diagonal)
      for (int a = 0; a < 256; ++a) {
        alpha[a] = uint32_t(
            std::clamp(f.matrix[18] * float(a) / 255 + f.matrix[19], 0.f, 1.f) *
                255 +
            .5f);
        ratio[a] = a ? float(alpha[a]) / a : 0;
      }
    if (diagonal && !alpha_only) {
      channels.resize(3 * 65536);
      for (int i = 0; i < 3; ++i)
        for (int a = 0; a < 256; ++a)
          for (int c = 0; c < 256; ++c) {
            float v = std::clamp(f.matrix[i * 5 + i] * (a ? float(c) / a : 0) +
                    f.matrix[i * 5 + 4],
                0.f, 1.f);
            channels[size_t(i) * 65536 + a * 256 + c] =
                uint8_t(v * alpha[a] + .5f);
          }
    }
  }
  uint32_t operator()(uint32_t p) const {
    if (!alpha_only) {
      if (!diagonal)
        return Color(p, filter);
      uint32_t a = p >> 24, base = a * 256;
      return alpha[a] << 24 |
          uint32_t(channels[base + ((p >> 16) & 255)]) << 16 |
          uint32_t(channels[65536 + base + ((p >> 8) & 255)]) << 8 |
          channels[131072 + base + (p & 255)];
    }
    uint32_t a = p >> 24, out = alpha[a];
    if (a == out)
      return p;
    const float scale = ratio[a];
    return out << 24 | uint32_t(((p >> 16) & 255) * scale + .5f) << 16 |
        uint32_t(((p >> 8) & 255) * scale + .5f) << 8 |
        uint32_t((p & 255) * scale + .5f);
  }
};
struct Bitmap {
  int width, height;
  std::vector<uint32_t> pixels;
  Bitmap(int w, int h) : width(w), height(h), pixels(size_t(w) * h) {}
  uint32_t at(int x, int y, FilterEdge edge = FilterEdge::Transparent) const {
    if (edge == FilterEdge::Clamp) {
      x = std::clamp(x, 0, width - 1);
      y = std::clamp(y, 0, height - 1);
    } else if (edge == FilterEdge::Wrap) {
      x = (x % width + width) % width;
      y = (y % height + height) % height;
    } else if (x < 0 || y < 0 || x >= width || y >= height)
      return 0;
    return pixels[size_t(y) * width + x];
  }
};
// Exact separable Gaussian for small sigmas; three running box sums for large
// sigmas avoid work proportional to radius. Intermediates remain premultiplied.
inline Bitmap BlurAxis(
    const Bitmap &src, float sigma, bool vertical, FilterEdge edge) {
  if (sigma < .01f)
    return src;
  Bitmap out(src.width, src.height);
  int radius = int(std::ceil(3 * sigma));
  std::vector<float> weights(size_t(2 * radius + 1));
  float sum = 0;
  for (int i = -radius; i <= radius; ++i)
    sum += weights[i + radius] = std::exp(-float(i * i) / (2 * sigma * sigma));
  for (auto &w : weights)
    w /= sum;
  for (int y = 0; y < src.height; ++y)
    for (int x = 0; x < src.width; ++x) {
      Pixel p{};
      for (int k = -radius; k <= radius; ++k) {
        auto q = Unpack(
            src.at(x + (vertical ? 0 : k), y + (vertical ? k : 0), edge));
        for (int c = 0; c < 4; ++c)
          p[c] += q[c] * weights[k + radius];
      }
      out.pixels[size_t(y) * src.width + x] = Pack(p);
    }
  return out;
}
inline Bitmap BoxAxis(
    const Bitmap &src, int radius, bool vertical, FilterEdge edge) {
  if (!radius)
    return src;
  Bitmap out(src.width, src.height);
  int lines = vertical ? src.width : src.height,
      length = vertical ? src.height : src.width;
  const uint32_t divisor = uint32_t(2 * radius + 1);
  const uint32_t reciprocal = ((1u << 24) + divisor - 1) / divisor;
  std::vector<uint32_t> row(size_t(length) + 2 * radius + 1);
  for (int line = 0; line < lines; ++line) {
    for (int i = -radius; i < length + radius; ++i)
      row[i + radius] = src.at(vertical ? line : i, vertical ? i : line, edge);
    std::array<uint32_t, 4> sum{};
    for (uint32_t i = 0; i < divisor; ++i)
      for (int c = 0; c < 4; ++c)
        sum[c] += (row[i] >> (8 * c)) & 255;
    for (int i = 0; i < length; ++i) {
      uint32_t p = 0;
      for (int c = 0; c < 4; ++c)
        p |= ((sum[c] * reciprocal + (1u << 23)) >> 24) << (8 * c);
      out.pixels[vertical ? size_t(i) * src.width + line
                          : size_t(line) * src.width + i] = p;
      uint32_t remove = row[i], add = row[i + divisor];
      for (int c = 0; c < 4; ++c)
        sum[c] += ((add >> (8 * c)) & 255) - ((remove >> (8 * c)) & 255);
    }
  }
  return out;
}
inline Bitmap Transpose(const Bitmap &src) {
  Bitmap out(src.height, src.width);
  for (int by = 0; by < src.height; by += 32)
    for (int bx = 0; bx < src.width; bx += 32)
      for (int y = by; y < std::min(by + 32, src.height); ++y)
        for (int x = bx; x < std::min(bx + 32, src.width); ++x)
          out.pixels[size_t(x) * src.height + y] =
              src.pixels[size_t(y) * src.width + x];
  return out;
}
inline Bitmap Gaussian(
    Bitmap src, float sigma, bool vertical, FilterEdge edge) {
  if (sigma < .01f)
    return src;
  if (vertical)
    return Transpose(Gaussian(Transpose(src), sigma, false, edge));
  if (sigma < 2)
    return BlurAxis(src, sigma, false, edge);
  int lower = int(std::floor(std::sqrt(4 * sigma * sigma + 1)));
  if (!(lower & 1))
    --lower;
  int upper = lower + 2;
  int count = int(
      std::lround((12 * sigma * sigma - 3 * lower * lower - 12 * lower - 9) /
          (-4.f * lower - 4)));
  int radii[3];
  int pad = 0;
  for (int i = 0; i < 3; ++i) {
    radii[i] = ((i < count ? lower : upper) - 1) / 2;
    pad += radii[i];
  }
  // Keep the halo between passes. Cropping every box pass incorrectly darkens
  // edges.
  Bitmap expanded(src.width + 2 * pad, src.height);
  for (int y = 0; y < src.height; ++y)
    for (int x = 0; x < expanded.width; ++x)
      expanded.pixels[size_t(y) * expanded.width + x] =
          src.at(x - pad, y, edge);
  for (int radius : radii)
    expanded = BoxAxis(expanded, radius, false, FilterEdge::Transparent);
  for (int y = 0; y < src.height; ++y)
    std::copy_n(expanded.pixels.data() + size_t(y) * expanded.width + pad,
        src.width, src.pixels.data() + size_t(y) * src.width);
  return src;
}
// Sliding monotonic queues: O(pixels), independent of morphology radius.
inline Bitmap MorphAxis(
    const Bitmap &src, int radius, bool vertical, bool dilate) {
  if (!radius)
    return src;
  if (vertical)
    return Transpose(MorphAxis(Transpose(src), radius, false, dilate));
  Bitmap out(src.width, src.height);
  int lines = src.height, length = src.width;
  std::vector<int> queue(size_t(length) + 2 * radius);
  std::vector<uint32_t> values(size_t(length) + 2 * radius);
  for (int line = 0; line < lines; ++line)
    for (int c = 0; c < 4; ++c) {
      for (int i = 0; i < length; ++i)
        values[i + radius] =
            (src.pixels[size_t(line) * src.width + i] >> (8 * c)) & 255;
      int head = 0, tail = 0;
      auto value = [&](int i) { return values[i + radius]; };
      for (int i = -radius; i < length + radius; ++i) {
        while (head < tail && queue[head] < i - 2 * radius)
          ++head;
        auto v = value(i);
        while (head < tail &&
            (dilate ? value(queue[tail - 1]) <= v
                    : value(queue[tail - 1]) >= v))
          --tail;
        queue[tail++] = i;
        int pos = i - radius;
        if (pos >= 0)
          out.pixels[vertical ? size_t(pos) * src.width + line
                              : size_t(line) * src.width + pos] |=
              value(queue[head]) << (8 * c);
      }
    }
  return out;
}
inline Bitmap Apply(
    const Bitmap &src, const ImageFilterSpec &f, const Bitmap *map = nullptr) {
  if (f.kind == FilterKind::Blur)
    return Gaussian(
        Gaussian(src, f.sigma_x, false, f.edge), f.sigma_y, true, f.edge);
  if (f.kind == FilterKind::Erode || f.kind == FilterKind::Dilate)
    return MorphAxis(
        MorphAxis(src, f.radius_x, false, f.kind == FilterKind::Dilate),
        f.radius_y, true, f.kind == FilterKind::Dilate);
  Bitmap out(src.width, src.height);
  for (int y = 0; y < src.height; ++y)
    for (int x = 0; x < src.width; ++x) {
      if (f.kind == FilterKind::Displacement) {
        auto m = Straight(Unpack(map->at(x, y)));
        int sx = int(std::floor(x + f.scale * (m[f.x_channel] - .5f) + .5f));
        int sy = int(std::floor(y + f.scale * (m[f.y_channel] - .5f) + .5f));
        out.pixels[size_t(y) * src.width + x] = src.at(sx, sy);
      } else {
        Pixel p{};
        for (int ky = 0; ky < f.height; ++ky)
          for (int kx = 0; kx < f.width; ++kx) {
            auto q = Unpack(
                src.at(x + kx - f.target_x, y + ky - f.target_y, f.edge));
            if (f.preserve_alpha)
              q = Straight(q);
            float k = f.kernel[size_t(f.height - 1 - ky) * f.width +
                          (f.width - 1 - kx)] /
                f.divisor;
            for (int c = 0; c < 4; ++c)
              p[c] += q[c] * k;
          }
        p[3] = f.preserve_alpha ? Unpack(src.at(x, y))[3]
                                : std::clamp(p[3] + f.bias, 0.f, 1.f);
        for (int c = 0; c < 3; ++c)
          p[c] = f.preserve_alpha ? std::clamp(p[c] + f.bias, 0.f, 1.f) * p[3]
                                  : p[c] + f.bias;
        out.pixels[size_t(y) * src.width + x] = Pack(p);
      }
    }
  return out;
}
} // namespace filters
} // namespace luna::backend
#endif
