#include "render/renderer.h"

#include "lua/util.h"

namespace luna {

Renderer::Renderer()
    : window_canvas_ref_(LUA_NOREF), frame_canvas_ref_(LUA_NOREF) {}

void Renderer::PushFrameCanvas(lua_State *L) const {
  lua_rawgeti(L, LUA_REGISTRYINDEX, frame_canvas_ref_);
}

bool Renderer::IsFrameCanvas(lua_State *L, int index) const {
  if (frame_canvas_ref_ == LUA_NOREF)
    return false;
  if (index < 0)
    index = lua_gettop(L) + index + 1;
  PushFrameCanvas(L);
  const bool same = lua_rawequal(L, index, -1);
  lua_pop(L, 1);
  return same;
}

void Renderer::ReleaseFrameCanvas(lua_State *L) {
  if (L && frame_canvas_ref_ != LUA_NOREF)
    luaL_unref(L, LUA_REGISTRYINDEX, frame_canvas_ref_);
  frame_canvas_ref_ = LUA_NOREF;
}

void Renderer::ReleaseLua(lua_State *L) {
  ReleaseFrameCanvas(L);
  if (L && window_canvas_ref_ != LUA_NOREF)
    luaL_unref(L, LUA_REGISTRYINDEX, window_canvas_ref_);
  window_canvas_ref_ = LUA_NOREF;
  lua_ = nullptr;
}

} // namespace luna
