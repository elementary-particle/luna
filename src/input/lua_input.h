#ifndef LUNA_INPUT_LUA_INPUT_H
#define LUNA_INPUT_LUA_INPUT_H

struct lua_State;

namespace luna {

class InputSystem;

namespace lua_input {

void Bind(lua_State *state, InputSystem &input);

} // namespace lua_input
} // namespace luna

#endif
