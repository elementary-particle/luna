#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include "render/blend2d/canvas.h"

namespace {
using namespace luna::backend::blend2d;

void Require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

Image Render(int dx, int dy, double scale, int layers, uint32_t workers,
    bool rounded, bool gradient, bool phone) {
  Image source;
  Require(source.image.create(64, 64, BL_FORMAT_PRGB32) == BL_SUCCESS,
      "image allocation failed");
  BLContext pattern(source.image);
  pattern.fill_all(BLRgba32(0xFFFF0000));
  pattern.fill_rect(32, 0, 32, 64, BLRgba32(0xFF00FF00));
  pattern.end();

  Canvas canvas;
  canvas.Init(BLImage(phone ? 3168 : 400, phone ? 1440 : 320, BL_FORMAT_PRGB32), BLFontManager(),
      BLMatrix2D(scale, 0, 0, scale, dx, dy), workers);
  canvas.Clear(0xFF000000);
  // Reproduce a letterboxed logical viewport and nested dialogue/content layers.
  canvas.ClipRect(0, 0, phone ? 1280 : 180, phone ? 720 : 140);
  for (int i = 0; i < layers; ++i) canvas.SaveLayer(nullptr);
  canvas.Save();
  const int left = phone ? 76 : 10, top = phone ? 538 : 10;
  if (rounded) canvas.ClipRoundRect(left, top, 96, 96, 12, 12);
  else canvas.ClipRect(left, top, 96, 96);
  canvas.Translate(left, top);
  canvas.Scale(1.5, 1.5);
  canvas.ClipRect(0, 0, 64, 64);
  Shader shader;
  std::string error;
  if (gradient) {
    const uint32_t colors[] = {0xFFFF0000, 0xFF00FF00};
    Require(shader.MakeLinearGradient(0, 0, 64, 64, colors, {},
                BL_EXTEND_MODE_PAD, &error), "gradient failed");
  } else {
    shader.MakeImage(&source, luna::backend::ImageSamplingMode::kLinear,
        BL_EXTEND_MODE_PAD, &error);
    Require(error.empty(), "image shader failed");
  }
  Paint paint;
  paint.SetShader(shader);
  canvas.DrawRect(0, 0, 64, 64, &paint);
  canvas.Restore();
  for (int i = 0; i < layers; ++i) canvas.Restore();
  Image result;
  Require(canvas.Snapshot(&result, &error), "snapshot failed");
  return result;
}

uint32_t Pixel(const BLImageData &data, int x, int y) {
  uint32_t result;
  std::memcpy(&result, static_cast<const uint8_t *>(data.pixel_data) +
      y * data.stride + x * 4, sizeof(result));
  return result;
}
} // namespace

int main() {
  int cases = 0;
  for (bool phone : {false, true})
  for (auto offset : {BLPointI(0, 0), BLPointI(40, 0), BLPointI(0, 30), BLPointI(40, 30)})
    for (double scale : {0.75, 1.0, 1.5})
      for (int layers : {0, 1, 2})
        for (uint32_t workers : {0u, 2u})
          for (bool gradient : {false, true}) {
            const auto origin = phone ? BLPointI(304, 0) : offset;
            const double zoom = phone ? 2.0 : scale;
            // Only one phone geometry; retain the small viewport matrix above.
            if (phone && (offset != BLPointI(0, 0) || scale != 1.0)) continue;
            ++cases;
            auto reference = Render(origin.x, origin.y, zoom, layers, workers, false, gradient, phone);
            auto rounded = Render(origin.x, origin.y, zoom, layers, workers, true, gradient, phone);
            BLImageData a, b;
            Require(reference.image.get_data(&a) == BL_SUCCESS &&
                rounded.image.get_data(&b) == BL_SUCCESS, "pixel access failed");
            // Stay clear of antialiased rounded corners; only shader placement
            // should determine these pixels, independently of clipping strategy.
            for (int y = 26; y < 90; ++y) for (int x = 26; x < 90; ++x) {
              const int px = static_cast<int>(std::floor(origin.x + (x + (phone ? 66 : 0)) * zoom));
              const int py = static_cast<int>(std::floor(origin.y + (y + (phone ? 528 : 0)) * zoom));
              Require(Pixel(a, px, py) != 0xFF000000, "reference did not draw");
              if (Pixel(a, px, py) != Pixel(b, px, py)) {
                std::fprintf(stderr, "offset=%d,%d scale=%g layers=%d workers=%u gradient=%d\n",
                    origin.x, origin.y, zoom, layers, workers, gradient);
                throw std::runtime_error("masked shader differs from unclipped interior");
              }
            }
          }
  std::printf("Blend2D layer coordinates passed: %d image/gradient cases\n", cases);
}
