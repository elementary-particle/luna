#include "render/common/filters.h"
#include <chrono>
#include <cstdio>
using namespace luna::backend;
int main() {
  filters::Bitmap source(1920, 1080), mask(1920, 1080);
  for (size_t i = 0; i < source.pixels.size(); ++i) {
    source.pixels[i] = 0xff000000u | uint32_t(i * 271);
    mask.pixels[i] = uint32_t(i % 256) * 0x01010101u;
  }
  auto measure = [&](const char *name, auto operation) {
    auto warm = operation();
    std::array<double, 5> samples{};
    uint32_t checksum = warm.pixels[100];
    for (auto &sample : samples) {
      auto start = std::chrono::steady_clock::now();
      auto out = operation();
      sample = std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - start)
                   .count();
      checksum += out.pixels[100];
    }
    std::sort(samples.begin(), samples.end());
    std::printf(
        "%-24s median %7.2f ms  checksum %08x\n", name, samples[2], checksum);
  };
  PixelFilter p;
  p.matrix[18] = 8;
  p.matrix[19] = -3.5;
  filters::ColorKernel threshold(p);
  measure("alpha threshold", [&] {
    auto out = mask;
    for (auto &v : out.pixels)
      v = threshold(v);
    return out;
  });
  p = {};
  p.matrix[0] = p.matrix[6] = p.matrix[12] = -1;
  p.matrix[4] = p.matrix[9] = p.matrix[14] = 1;
  filters::ColorKernel invert(p);
  measure("RGB invert", [&] {
    auto out = source;
    for (auto &v : out.pixels)
      v = invert(v);
    return out;
  });
  ImageFilterSpec f;
  f.sigma_x = f.sigma_y = 8;
  measure("blur sigma 8", [&] { return filters::Apply(source, f); });
  f = {};
  f.kind = FilterKind::Dilate;
  f.radius_x = f.radius_y = 8;
  measure("dilate radius 8", [&] { return filters::Apply(source, f); });
  f = {};
  f.kind = FilterKind::Convolution;
  f.width = f.height = 3;
  f.kernel = {0, -1, 0, -1, 5, -1, 0, -1, 0};
  f.target_x = f.target_y = 1;
  measure("convolution 3x3", [&] { return filters::Apply(source, f); });
  f = {};
  f.kind = FilterKind::Displacement;
  f.scale = 8;
  measure("displacement", [&] { return filters::Apply(source, f, &mask); });
}
