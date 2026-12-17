#include "render/blend2d/renderer.h"

#include <cstring>
#include <utility>

#include "lua/util.h"
#include "render/blend2d/canvas.h"
#include "render/blend2d/lua_canvas.h"

namespace luna::backend::blend2d {

namespace {

BLContextCreateInfo MakeContextCreateInfo(uint32_t thread_count) {
  BLContextCreateInfo info{};
  info.flags = thread_count > 0 ? BL_CONTEXT_CREATE_FLAG_FALLBACK_TO_SYNC : 0u;
  info.thread_count = thread_count;
  return info;
}

bool BeginContext(BLContext *ctx, BLImage &image, uint32_t thread_count) {
  if (thread_count == 0) {
    return ctx->begin(image) == BL_SUCCESS;
  }
  const BLContextCreateInfo info = MakeContextCreateInfo(thread_count);
  return ctx->begin(image, info) == BL_SUCCESS;
}

} // namespace

void Blend2dRenderer::ReleaseLua(lua_State *L) {
  if (L && frame_canvas_ref_ != LUA_NOREF) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, frame_canvas_ref_);
    lua::Check<Canvas>(L, -1)->TakeTopImage();
    lua_pop(L, 1);
  }
  Renderer::ReleaseLua(L);
}

int Blend2dRenderer::L_MakeCanvas(lua_State *L) {
  auto *renderer =
      static_cast<Blend2dRenderer *>(lua_touserdata(L, lua_upvalueindex(1)));
  const int width = static_cast<int>(luaL_checkinteger(L, 1));
  const int height = static_cast<int>(luaL_checkinteger(L, 2));

  if (width <= 0 || height <= 0) {
    return luaL_error(L, "make_canvas: width and height must be positive");
  }

  BLImage image(width, height, BL_FORMAT_PRGB32);
  if (image.is_empty()) {
    return luaL_error(L, "make_canvas: failed to create image");
  }
  BLContext ctx;
  if (!BeginContext(&ctx, image, renderer->thread_count_)) {
    return luaL_error(L, "make_canvas: failed to create render context");
  }
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.clear_all();
  ctx.end();

  auto *canvas = lua::New<Canvas>(L);
  canvas->Init(std::move(image), renderer->font_mgr_,
      BLMatrix2D::make_identity(), renderer->thread_count_);
  lua::AccountNativeAllocation(L, size_t(width) * height * 4);
  return 1;
}

void Blend2dRenderer::BindLua(lua_State *L) {
  lua_ = L;

  if (lua::NewType<Image>(L)) {
    lua_pushcfunction(L, [](lua_State *L) {
      auto *image = lua::Check<Image>(L, 1);
      image->image.reset();
      return 0;
    });
    lua_setfield(L, -2, "destroy");
    lua_pushcfunction(L, [](lua_State *L) {
      auto *image = lua::Check<Image>(L, 1);
      const char *format = luaL_optstring(L, 2, "png");
      if (std::strcmp(format, "png") != 0)
        return luaL_argerror(L, 2, "supported image format: png");
      BLImageCodec codec;
      BLArray<uint8_t> data;
      if (codec.find_by_name("PNG") != BL_SUCCESS ||
          image->image.write_to_data(data, codec) != BL_SUCCESS) {
        lua_pushnil(L);
        lua_pushliteral(
            L, "image encoding failed (empty image or encoder failure)");
        return 2;
      }
      lua_pushlstring(
          L, reinterpret_cast<const char *>(data.data()), data.size());
      return 1;
    });
    lua_setfield(L, -2, "encode");
  }
  lua_pop(L, 1);

  BindCanvas(L);

  lua_pushlightuserdata(L, this);
  lua_pushcclosure(L, &L_MakeCanvas, 1);
  lua_setfield(L, -2, "make_canvas");

  lua::New<Canvas>(L);
  lua::Check<Canvas>(L, -1)->font_mgr = font_mgr_;
  lua_pushvalue(L, -1);
  window_canvas_ref_ = luaL_ref(L, LUA_REGISTRYINDEX);
  lua_setfield(L, -2, "window");
}

} // namespace luna::backend::blend2d
