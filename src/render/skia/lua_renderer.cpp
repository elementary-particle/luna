#include "render/skia/renderer.h"

#include <cstring>
#include <utility>

#include <skia/core/SkColorSpace.h>
#include <skia/core/SkData.h>
#include <skia/core/SkPixmap.h>
#include <skia/core/SkRect.h>
#include <skia/encode/SkPngEncoder.h>
#include <skia/gpu/graphite/Surface.h>

#include "lua/util.h"
#include "render/skia/canvas.h"
#include "render/skia/lua_canvas.h"

namespace luna::backend::skia {

void SkiaRenderer::ReleaseLua(lua_State *L) {
  if (L && frame_canvas_ref_ != LUA_NOREF) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, frame_canvas_ref_);
    lua::Check<Canvas>(L, -1)->set_sk(nullptr);
    lua_pop(L, 1);
  }
  Renderer::ReleaseLua(L);
}

int SkiaRenderer::L_MakeCanvas(lua_State *L) {
  SkiaRenderer *r =
      static_cast<SkiaRenderer *>(lua_touserdata(L, lua_upvalueindex(1)));
  int width = static_cast<int>(luaL_checkinteger(L, 1));
  int height = static_cast<int>(luaL_checkinteger(L, 2));

  if (width <= 0 || height <= 0) {
    return luaL_error(L, "make_canvas: width and height must be positive");
  }

  if (!r->EnsureGraphicsReady())
    return luaL_error(L, "%s", r->GetFatalError().c_str());
  sk_sp<SkSurface> surface = SkSurfaces::RenderTarget(
      r->sk_recorder_.get(), r->MakeSurfaceImageInfo(width, height));
  if (!surface) {
    return luaL_error(L, "make_canvas: failed to create render target");
  }

  Canvas *canvas = lua::New<Canvas>(L);
  canvas->set_font_manager(r->font_mgr_);
  canvas->set_surface(surface);
  lua::AccountNativeAllocation(L, size_t(width) * height * 4);
  return 1;
}

int SkiaRenderer::L_EncodeImage(lua_State *L) {
  auto *image = lua::Check<Image>(L, 1);
  const char *format = luaL_optstring(L, 2, "png");
  if (std::strcmp(format, "png") != 0)
    return luaL_argerror(L, 2, "supported image format: png");
  auto *r = static_cast<SkiaRenderer *>(lua_touserdata(L, lua_upvalueindex(1)));
  sk_sp<SkData> data;
  if (image->sk && !image->sk->isTextureBacked()) {
    data = SkPngEncoder::Encode(nullptr, image->sk.get(), {});
  } else if (image->sk && r->FlushWork()) {
    // Snapshot pixels may still be in the recorder. Submit them before
    // readback.
    using Result = std::unique_ptr<const SkImage::AsyncReadResult>;
    auto result = std::make_shared<Result>();
    auto info = SkImageInfo::Make(image->sk->width(), image->sk->height(),
        kRGBA_8888_SkColorType, kUnpremul_SkAlphaType,
        SkColorSpace::MakeSRGB());
    r->sk_context_->asyncRescaleAndReadPixels(
        image->sk.get(), info, SkIRect::MakeWH(info.width(), info.height()),
        SkImage::RescaleGamma::kSrc, SkImage::RescaleMode::kNearest,
        [](void *context, Result pixels) {
          std::unique_ptr<std::shared_ptr<Result>> owner(
              static_cast<std::shared_ptr<Result> *>(context));
          **owner = std::move(pixels);
        },
        new std::shared_ptr<Result>(result));
    r->sk_context_->submit(skgpu::graphite::SyncToCpu::kYes);
    if (*result) {
      SkPixmap pixels(info, (*result)->data(0), (*result)->rowBytes(0));
      data = SkPngEncoder::Encode(pixels, {});
    }
  }
  if (!data) {
    lua_pushnil(L);
    lua_pushliteral(
        L, "image encoding failed (empty image or pixel readback failure)");
    return 2;
  }
  lua_pushlstring(L, static_cast<const char *>(data->data()), data->size());
  return 1;
}

void SkiaRenderer::BindLua(lua_State *L) {
  lua_ = L;
  if (lua::NewType<Image>(L)) {
    lua_pushcfunction(L, [](lua_State *L) {
      Image *image = lua::Check<Image>(L, 1);
      image->sk.reset();
      return 0;
    });
    lua_setfield(L, -2, "destroy");
    lua_pushlightuserdata(L, this);
    lua_pushcclosure(L, &L_EncodeImage, 1);
    lua_setfield(L, -2, "encode");
  }
  lua_pop(L, 1);
  BindCanvas(L);

  lua_pushlightuserdata(L, this);
  lua_pushcclosure(L, &L_MakeCanvas, 1);
  lua_setfield(L, -2, "make_canvas");

  auto *window = lua::New<Canvas>(L);
  window->set_font_manager(font_mgr_);
  window->set_recorder(sk_recorder_.get());
  lua_pushvalue(L, -1);
  window_canvas_ref_ = luaL_ref(L, LUA_REGISTRYINDEX);
  lua_setfield(L, -2, "window");
}

} // namespace luna::backend::skia
