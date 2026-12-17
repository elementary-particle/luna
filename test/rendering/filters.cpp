#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <type_traits>

#include <skia/core/SkData.h>
#include <skia/core/SkImageInfo.h>

#include "lua/util.h"
#include "render/blend2d/canvas.h"
#include "render/blend2d/lua_canvas.h"
#include "render/common/filters.h"
#include "render/skia/canvas.h"
#include "render/skia/lua_canvas.h"

using namespace luna::backend;
namespace sk = luna::backend::skia;
void Require(bool b, const char *s) {
  if (!b)
    throw std::runtime_error(s);
}
filters::Bitmap Read(const blend2d::Image &image) {
  filters::Bitmap out(image.image.width(), image.image.height());
  BLImageData d;
  Require(image.image.get_data(&d) == BL_SUCCESS, "read BL pixels");
  for (int y = 0; y < out.height; ++y)
    std::memcpy(out.pixels.data() + size_t(y) * out.width,
        static_cast<const uint8_t *>(d.pixel_data) + y * d.stride,
        size_t(out.width) * 4);
  return out;
}
filters::Bitmap Read(const sk::Image &image) {
  filters::Bitmap out(image.sk->width(), image.sk->height());
  Require(image.sk->readPixels(nullptr,
              SkImageInfo::MakeN32Premul(out.width, out.height),
              out.pixels.data(), size_t(out.width) * 4, 0, 0),
      "read Skia pixels");
  return out;
}
blend2d::Image BLImageFrom(const filters::Bitmap &b) {
  blend2d::Image out;
  out.image.create(b.width, b.height, BL_FORMAT_PRGB32);
  BLImageData d;
  out.image.make_mutable(&d);
  for (int y = 0; y < b.height; ++y)
    std::memcpy(static_cast<uint8_t *>(d.pixel_data) + y * d.stride,
        b.pixels.data() + size_t(y) * b.width, size_t(b.width) * 4);
  return out;
}
sk::Image SkImageFrom(const filters::Bitmap &b) {
  return sk::Image(
      SkImages::RasterFromData(SkImageInfo::MakeN32Premul(b.width, b.height),
          SkData::MakeWithCopy(b.pixels.data(), b.pixels.size() * 4),
          size_t(b.width) * 4));
}
void Compare(const filters::Bitmap &a, const filters::Bitmap &b, int tolerance,
    const char *name) {
  int max = 0;
  double square = 0;
  for (size_t i = 0; i < a.pixels.size(); ++i)
    for (int c = 0; c < 4; ++c) {
      int delta = std::abs(int((a.pixels[i] >> (c * 8)) & 255) -
          int((b.pixels[i] >> (c * 8)) & 255));
      max = std::max(max, delta);
      square += delta * delta;
    }
  std::printf("%s: max=%d rmse=%.3f\n", name, max,
      std::sqrt(square / (a.pixels.size() * 4)));
  if (max > tolerance) {
    int shown = 0;
    for (size_t i = 0; i < a.pixels.size() && shown < 12; ++i)
      if (a.pixels[i] != b.pixels[i]) {
        std::printf(" difference (%zu,%zu): %08x %08x\n", i % a.width,
            i / a.width, a.pixels[i], b.pixels[i]);
        ++shown;
      }
  }
  Require(max <= tolerance, name);
}
template <class B> void LuaAPI(void (*bind_canvas)(lua_State *)) {
  lua_State *L = luaL_newstate();
  luaL_openlibs(L);
  lua::NewType<typename B::Image>(L);
  lua_pop(L, 1);
  bind_canvas(L);
  auto *canvas = lua::New<typename B::Canvas>(L);
  if constexpr (std::is_same_v<B, blend2d::Backend>)
    canvas->Init(BLImage(24, 24, BL_FORMAT_PRGB32), BLFontManager());
  else
    canvas->set_surface(SkSurfaces::Raster(SkImageInfo::MakeN32Premul(24, 24)));
  lua_setglobal(L, "canvas");
  const char *script = R"(
    local c=canvas
    local identity=c:pixel_filter{type='matrix',values={1,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,0,0,1,0}}
    c:clear(0)
    c:draw_rect(1,1,10,10,{shader=0xff804020,pixel_filter=identity})
    local src=c:snapshot()
    for _,type in ipairs{'brightness','contrast','opacity','invert','saturate','hue_rotate','luminance_to_alpha'} do
      assert(c:filter_image(src,c:pixel_filter{type=type,amount=.5}))
    end
    for _,desc in ipairs{
      {type='blur',sigma_x=2}, {type='erode',radius_x=1}, {type='dilate',radius_y=2},
      {type='convolution',width=1,kernel={1}},
      {type='displacement',map=src,scale=5,x_channel='r',y_channel='a'}
    } do assert(c:filter_image(src,c:image_filter(desc))) end
    for _,desc in ipairs{
      {type='blur',sigma_x=-1}, {type='blur',sigma_y=0/0}, {type='blur',sigma_x=1/0},
      {type='blur',sigma_x=257}, {type='blur',edge='wrap'},
      {type='blur',typo=2}, {type='erode',radius_x=.5},
      {type='convolution',width=0}, {type='convolution',width=31,height=31},
      {type='erode',radius_x=1.000000001},
      {type='convolution',width=1,kernel={1},divisor=1e-30}, {type='convolution',width=1,kernel={1},divisor=0},
      {type='convolution',width=1,kernel={1},target_x=1},
      {type='convolution',width=1,kernel={1},preserve_alpha='yes'},
      {type='displacement',map=src,x_channel='x'}, {type='displacement',map=identity}
    } do assert(not pcall(c.image_filter,c,desc)) end
    assert(not pcall(c.pixel_filter,c,{type='matrix',values={1}}))
    assert(not pcall(c.pixel_filter,c,{type='brightness',amount=0/0}))
    assert(not pcall(c.filter_image,c,src,{}))
    local opaque=c:pixel_filter{type='matrix',values={1,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,0,0,0,1}}
    c:save(); c:clip_rect(2,2,8,8)
    c:save_layer{pixel_filter=opaque}; c:restore(); c:restore()
  )";
  if (luaL_dostring(L, script)) {
    std::fprintf(stderr, "%s\n", lua_tostring(L, -1));
    throw std::runtime_error("Lua filters");
  }
  lua_close(L);
}
template <class B>
filters::Bitmap Painted(
    bool layer, bool gradient, bool clipped, bool rounded = false) {
  typename B::Canvas canvas;
  if constexpr (std::is_same_v<B, blend2d::Backend>)
    canvas.Init(BLImage(32, 24, BL_FORMAT_PRGB32), BLFontManager());
  else
    canvas.set_surface(SkSurfaces::Raster(SkImageInfo::MakeN32Premul(32, 24)));
  canvas.Clear(0);
  canvas.Translate(3, 2);
  if (clipped) {
    if (rounded)
      canvas.ClipRoundRect(2, 2, 12, 12, 3, 3);
    else
      canvas.ClipRect(2, 2, 12, 12);
  }
  typename B::Shader shader;
  std::string error;
  if (gradient) {
    uint32_t colors[] = {0x00804020, 0xc0804020};
    shader.MakeLinearGradient(
        0, 0, 16, 0, colors, {}, B::DefaultTileMode(), &error);
  } else
    shader.MakeSolidColor(0x80804020);
  typename B::Paint paint;
  paint.SetShader(shader);
  paint.SetAlpha(.6);
  PixelFilter filter;
  filter.matrix[18] = 1.5;
  filter.matrix[19] = .2;
  paint.SetPixelFilter(filter);
  if (layer) {
    canvas.SaveLayer(&paint);
    typename B::Paint source;
    source.SetShader(shader);
    canvas.DrawRect(0, 0, 16, 16, &source);
    canvas.Restore();
  } else
    canvas.DrawRect(0, 0, 16, 16, &paint);
  typename B::Image out;
  Require(canvas.Snapshot(&out, &error), error.c_str());
  return Read(out);
}
template <class B> void CanvasTransfer() {
  typename B::Canvas source, target;
  if constexpr (std::is_same_v<B, blend2d::Backend>) {
    source.Init(BLImage(2, 2, BL_FORMAT_PRGB32), BLFontManager());
    target.Init(BLImage(8, 8, BL_FORMAT_PRGB32), BLFontManager());
  } else {
    source.set_surface(SkSurfaces::Raster(SkImageInfo::MakeN32Premul(2, 2)));
    target.set_surface(SkSurfaces::Raster(SkImageInfo::MakeN32Premul(8, 8)));
  }
  source.Clear(0xffff0000); target.Clear(0xff0000ff);
  target.SaveLayer(nullptr);
  target.ClipRect(0, 0, 6, 6); target.Scale(2, 2);
  std::string error;
  Require(target.DrawCanvas(source, 1, 1, &error), error.c_str());
  target.Restore();
  source.Clear(0xff00ff00);
  typename B::Image result;
  Require(target.Snapshot(&result, &error), error.c_str());
  auto pixels = Read(result);
  Require(pixels.pixels[3 * 8 + 3] == 0xffff0000, "canvas transfer changed after source write");
  Require(pixels.pixels[0] == 0xff0000ff, "canvas transfer ignored transform/layer bounds");
  // Explicit destination units must compose with the target transform and clip.
  target.Clear(0xff0000ff);
  target.Save();
  target.Translate(1, 1);
  target.Scale(2, 2);
  target.ClipRect(0, 0, 2, 3);
  Require(target.DrawCanvas(source, 0, 0, &error, 1, 3), error.c_str());
  target.Restore();
  Require(target.Snapshot(&result, &error), error.c_str());
  pixels = Read(result);
  Require(pixels.pixels[2 * 8 + 2] == 0xff00ff00, "explicit canvas size missing source");
  Require(pixels.pixels[5 * 8 + 2] == 0xff00ff00, "explicit canvas height ignored");
  Require(pixels.pixels[2 * 8 + 4] == 0xff0000ff, "explicit canvas width ignored");
  Require(pixels.pixels[0] == 0xff0000ff, "explicit canvas origin ignored");
}

void CPUReference() {
  PixelFilter identity;
  Require(filters::Color(0x80402010, identity) == 0x80402010,
      "straight/premul identity");
  PixelFilter alpha;
  alpha.matrix[18] = 0;
  alpha.matrix[19] = 1;
  Require(
      filters::Color(0, alpha) == 0xff000000, "transparent black alpha bias");
  PixelFilter diagonal;
  diagonal.matrix[0] = -1;
  diagonal.matrix[4] = 1;
  diagonal.matrix[6] = .75;
  diagonal.matrix[9] = .12;
  diagonal.matrix[18] = .8;
  diagonal.matrix[19] = .1;
  filters::ColorKernel lookup(diagonal);
  for (int a = 0; a < 256; ++a)
    for (int c = 0; c <= a; ++c) {
      uint32_t p = uint32_t(a) << 24 | uint32_t(c) * 0x010101;
      uint32_t actual = lookup(p), expected = filters::Color(p, diagonal);
      for (int ch = 0; ch < 4; ++ch)
        Require(std::abs(int((actual >> (8 * ch)) & 255) -
                    int((expected >> (8 * ch)) & 255)) <= 1,
            "compiled channel lookup");
    }
  filters::Bitmap input(9, 7);
  for (size_t i = 0; i < input.pixels.size(); ++i)
    input.pixels[i] = 0xff000000u | uint32_t(i * 91237);
  for (bool dilate : {false, true})
    for (int rx : {0, 1, 8})
      for (int ry : {0, 2, 7}) {
        ImageFilterSpec f;
        f.kind = dilate ? FilterKind::Dilate : FilterKind::Erode;
        f.radius_x = rx;
        f.radius_y = ry;
        auto output = filters::Apply(input, f);
        for (int y = 0; y < input.height; ++y)
          for (int x = 0; x < input.width; ++x) {
            uint32_t expected = 0;
            for (int c = 0; c < 4; ++c) {
              uint32_t v = dilate ? 0 : 255;
              for (int dy = -ry; dy <= ry; ++dy)
                for (int dx = -rx; dx <= rx; ++dx) {
                  uint32_t q = (input.at(x + dx, y + dy) >> (8 * c)) & 255;
                  v = dilate ? std::max(v, q) : std::min(v, q);
                }
              expected |= v << (8 * c);
            }
            Require(output.at(x, y) == expected,
                "sliding morphology versus naive oracle");
          }
      }
}
int main() {
  try {
    filters::Bitmap fixture(32, 24);
    for (int y = 0; y < 24; ++y)
      for (int x = 0; x < 32; ++x) {
        float a = float((x * 19 + y * 31) % 256) / 255;
        fixture.pixels[size_t(y) * 32 + x] =
            filters::Pack({a * x / 31, a * y / 23, a * .3f, a});
      }
    auto bi = BLImageFrom(fixture);
    auto si = SkImageFrom(fixture);
    blend2d::Canvas bc;
    bc.Init(BLImage(32, 24, BL_FORMAT_PRGB32), BLFontManager());
    sk::Canvas sc;
    sc.set_surface(SkSurfaces::Raster(SkImageInfo::MakeN32Premul(32, 24)));
    std::string error;
    auto testPixel = [&](const PixelFilter &f, const char *name) {
      blend2d::Image bo;
      sk::Image so;
      Require(bc.FilterImage(bi, f, &bo, &error), error.c_str());
      Require(sc.FilterImage(si, f, &so, &error), error.c_str());
      Compare(Read(bo), Read(so), 2, name);
    };
    PixelFilter p;
    testPixel(p, "identity");
    p.matrix[18] = 4;
    p.matrix[19] = -1.5f;
    testPixel(p, "alpha threshold");
    p = {};
    p.matrix[0] = -.5;
    p.matrix[4] = .7;
    p.matrix[8] = .2;
    p.matrix[19] = .3;
    testPixel(p, "mixed RGBA with bias");
    auto testImage = [&](ImageFilterSpec f, int tolerance, const char *name) {
      ImageFilter<blend2d::Image> bf;
      static_cast<ImageFilterSpec &>(bf) = f;
      bf.map = bi;
      ImageFilter<sk::Image> sf;
      static_cast<ImageFilterSpec &>(sf) = f;
      sf.map = si;
      blend2d::Image bo;
      sk::Image so;
      Require(bc.FilterImage(bi, bf, &bo, &error), error.c_str());
      Require(sc.FilterImage(si, sf, &so, &error), error.c_str());
      if (f.kind == FilterKind::Displacement) {
        auto actual = Read(so);
        for (int y = 0; y < fixture.height; ++y)
          for (int x = 0; x < fixture.width; ++x) {
            auto m = filters::Straight(filters::Unpack(fixture.at(x, y)));
            float sx = x + f.scale * (m[f.x_channel] - .5f) + .5f;
            float sy = y + f.scale * (m[f.y_channel] - .5f) + .5f;
            bool found = false;
            // Skia's half/float evaluation can select either nearest texel at
            // an exact half-pixel tie. No tolerance away from those boundaries.
            for (float dx : {-0.00001f, 0.00001f})
              for (float dy : {-0.00001f, 0.00001f})
                found |= actual.at(x, y) ==
                    fixture.at(
                        int(std::floor(sx + dx)), int(std::floor(sy + dy)));
            Require(found, "nearest displacement sampling");
          }
        std::puts(
            "displacement: nearest samples agree (half-pixel ties allowed)");
      } else
        Compare(Read(bo), Read(so), tolerance, name);
    };
    ImageFilterSpec f;
    f.kind = FilterKind::Convolution;
    f.width = 3;
    f.height = 1;
    f.kernel = {1, 0, 0};
    f.target_x = 1;
    for (auto edge :
        {FilterEdge::Transparent, FilterEdge::Clamp, FilterEdge::Wrap}) {
      f.edge = edge;
      testImage(f, 1, "asymmetric convolution");
    }
    f.width = 3;
    f.height = 3;
    f.target_y = 1;
    f.kernel = {0, -1, 0, -1, 5, -1, 0, -1, 0};
    testImage(f, 2, "sharpen");
    f.preserve_alpha = true;
    f.bias = .1;
    testImage(f, 2, "preserve alpha convolution");
    f.preserve_alpha = false;
    testImage(f, 2, "convolution with alpha bias");
    f = {};
    f.kind = FilterKind::Convolution;
    f.width = f.height = 16;
    f.target_x = f.target_y = 8;
    f.kernel.resize(256);
    f.kernel[7 * 16 + 7] = 1;
    testImage(f, 1, "maximum convolution kernel");
    f = {};
    f.kind = FilterKind::Erode;
    f.radius_x = 2;
    f.radius_y = 1;
    testImage(f, 0, "erode");
    f.kind = FilterKind::Dilate;
    testImage(f, 0, "dilate");
    f = {};
    f.kind = FilterKind::Displacement;
    f.scale = 6.3f;
    f.x_channel = 0;
    f.y_channel = 3;
    testImage(f, 1, "displacement");
    f = {};
    f.sigma_x = .8;
    f.sigma_y = 1.2;
    testImage(f, 3, "small gaussian");
    f.sigma_x = 5;
    f.sigma_y = 7;
    testImage(f, 8, "large gaussian");
    f.edge = FilterEdge::Clamp;
    testImage(f, 8, "clamped gaussian");
    for (bool layer : {false, true})
      for (bool gradient : {false, true})
        for (bool clipped : {false, true})
          Compare(Painted<blend2d::Backend>(layer, gradient, clipped),
              Painted<sk::Backend>(layer, gradient, clipped), gradient ? 8 : 3,
              layer ? "filtered layer" : "filtered geometry");
    Compare(Painted<blend2d::Backend>(false, false, true, true),
        Painted<blend2d::Backend>(true, false, true, true), 2,
        "Blend2D filtered rounded layer coverage");
    Compare(Painted<sk::Backend>(false, false, true, true),
        Painted<sk::Backend>(true, false, true, true), 2,
        "Skia filtered rounded layer coverage");
    CanvasTransfer<blend2d::Backend>();
    CanvasTransfer<sk::Backend>();
    CPUReference();
    LuaAPI<blend2d::Backend>(blend2d::BindCanvas);
    LuaAPI<sk::Backend>(sk::BindCanvas);
    std::puts("Filter tests passed");
  } catch (const std::exception &e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
  }
}
