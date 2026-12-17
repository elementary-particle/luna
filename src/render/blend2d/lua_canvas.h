#ifndef LUNA_RENDER_BLEND2D_LUA_CANVAS_H
#define LUNA_RENDER_BLEND2D_LUA_CANVAS_H

struct lua_State;

namespace luna::backend::blend2d {

void BindCanvas(lua_State *L);

} // namespace luna::backend::blend2d

#endif
