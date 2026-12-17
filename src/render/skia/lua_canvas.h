#ifndef LUNA_RENDER_SKIA_LUA_CANVAS_H
#define LUNA_RENDER_SKIA_LUA_CANVAS_H

struct lua_State;

namespace luna::backend::skia {

void BindCanvas(lua_State *L);

} // namespace luna::backend::skia

#endif
