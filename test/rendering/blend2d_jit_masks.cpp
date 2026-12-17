#include <blend2d/blend2d.h>

#include <cstdio>
#include <stdexcept>

namespace {
void Require(BLResult result) {
  if (result != BL_SUCCESS) throw std::runtime_error("Blend2D operation failed");
}

BLImage Render(int width, bool rounded, bool fixed, bool baseline) {
  BLImage image;
  Require(image.create(width, 64, BL_FORMAT_A8));
  BLContextCreateInfo info{};
  if (fixed) info.flags = BL_CONTEXT_CREATE_FLAG_DISABLE_JIT;
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
  if (baseline && !fixed) {
    // Exercise the 128-bit fill loop even on AVX-capable development machines.
    info.flags = BL_CONTEXT_CREATE_FLAG_ISOLATED_JIT_RUNTIME |
        BL_CONTEXT_CREATE_FLAG_OVERRIDE_CPU_FEATURES;
    info.cpu_features = BL_RUNTIME_CPU_FEATURE_X86_SSE2;
  }
#else
  (void)baseline;
#endif
  BLContext ctx;
  Require(ctx.begin(image, info));
  Require(ctx.clear_all());
  Require(ctx.set_comp_op(BL_COMP_OP_SRC_COPY));
  BLPath path;
  if (rounded) Require(path.add_round_rect(BLRoundRect(1, 1, width - 2, 62, 6, 6)));
  else Require(path.add_rect(BLRect(1.5, 1.5, width - 3, 61)));
  Require(ctx.fill_path(path, BLRgba32(0xFFFFFFFFu)));
  Require(ctx.end());
  return image;
}
} // namespace

int main() {
  int cases = 0;
  // A8 stride equals width. Cover every alignment residue and small/large spans.
  for (int width = 16; width <= 260; ++width)
    for (int rounded = 0; rounded != 2; ++rounded)
      for (int baseline = 0; baseline != 2; ++baseline) {
        const auto expected = Render(width, rounded, true, baseline);
        const auto actual = Render(width, rounded, false, baseline);
        BLImageData a{}, b{};
        Require(expected.get_data(&a));
        Require(actual.get_data(&b));
        for (int y = 0; y < a.size.h; ++y)
          for (int x = 0; x < a.size.w; ++x) {
            const auto ref = static_cast<const unsigned char *>(a.pixel_data)[y * a.stride + x];
            const auto jit = static_cast<const unsigned char *>(b.pixel_data)[y * b.stride + x];
            if (ref != jit) {
              std::fprintf(stderr, "width=%d rounded=%d baseline=%d pixel=%d,%d fixed=%u jit=%u\n",
                  width, rounded, baseline, x, y, unsigned(ref), unsigned(jit));
              throw std::runtime_error("JIT mask differs from fixed pipeline");
            }
          }
        ++cases;
      }
  std::printf("Blend2D JIT masks passed: %d cases\n", cases);
}
