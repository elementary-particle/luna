#include "input/lua_input.h"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>

#include "input/input_names.h"
#include "input/input_system.h"
#include "lua/util.h"

namespace luna::lua_input {
namespace {

void PushString(lua_State *L, const char *field, const std::string &value) {
  if (!value.empty()) {
    lua_pushlstring(L, value.data(), value.size());
    lua_setfield(L, -2, field);
  }
}

void PushBool(lua_State *L, const char *field, bool value) {
  lua_pushboolean(L, value);
  lua_setfield(L, -2, field);
}

void PushInteger(lua_State *L, const char *field, lua_Integer value) {
  lua_pushinteger(L, value);
  lua_setfield(L, -2, field);
}

void PushNumber(lua_State *L, const char *field, lua_Number value) {
  lua_pushnumber(L, value);
  lua_setfield(L, -2, field);
}

void PushStringArray(
    lua_State *L, const char *field, const std::vector<std::string> &values) {
  lua_newtable(L);
  int i = 1;
  for (const std::string &value : values) {
    lua_pushlstring(L, value.data(), value.size());
    lua_rawseti(L, -2, i++);
  }
  lua_setfield(L, -2, field);
}

void PushNumberArray(
    lua_State *L, const char *field, const std::vector<double> &values) {
  lua_newtable(L);
  int i = 1;
  for (const double value : values) {
    lua_pushnumber(L, value);
    lua_rawseti(L, -2, i++);
  }
  lua_setfield(L, -2, field);
}

std::optional<Uint8> MouseButtonFromLua(lua_State *L, int index) {
  if (lua_type(L, index) == LUA_TNUMBER) {
    const lua_Integer button = lua_tointeger(L, index);
    if (button > 0 && button <= std::numeric_limits<Uint8>::max()) {
      return static_cast<Uint8>(button);
    }
    return std::nullopt;
  }

  const char *name = luaL_checkstring(L, index);
  const std::string stable = input::StableName(name);
  if (stable == "left") {
    return SDL_BUTTON_LEFT;
  }
  if (stable == "middle") {
    return SDL_BUTTON_MIDDLE;
  }
  if (stable == "right") {
    return SDL_BUTTON_RIGHT;
  }
  if (stable == "x1") {
    return SDL_BUTTON_X1;
  }
  if (stable == "x2") {
    return SDL_BUTTON_X2;
  }
  return std::nullopt;
}

void PushModifiers(lua_State *L, SDL_Keymod mod) {
  lua_newtable(L);
  PushInteger(L, "mask", static_cast<lua_Integer>(mod));
  PushBool(L, "shift", (mod & SDL_KMOD_SHIFT) != 0);
  PushBool(L, "ctrl", (mod & SDL_KMOD_CTRL) != 0);
  PushBool(L, "alt", (mod & SDL_KMOD_ALT) != 0);
  PushBool(L, "gui", (mod & SDL_KMOD_GUI) != 0);
  PushBool(L, "left_shift", (mod & SDL_KMOD_LSHIFT) != 0);
  PushBool(L, "right_shift", (mod & SDL_KMOD_RSHIFT) != 0);
  PushBool(L, "left_ctrl", (mod & SDL_KMOD_LCTRL) != 0);
  PushBool(L, "right_ctrl", (mod & SDL_KMOD_RCTRL) != 0);
  PushBool(L, "left_alt", (mod & SDL_KMOD_LALT) != 0);
  PushBool(L, "right_alt", (mod & SDL_KMOD_RALT) != 0);
  PushBool(L, "left_gui", (mod & SDL_KMOD_LGUI) != 0);
  PushBool(L, "right_gui", (mod & SDL_KMOD_RGUI) != 0);
  PushBool(L, "num_lock", (mod & SDL_KMOD_NUM) != 0);
  PushBool(L, "caps_lock", (mod & SDL_KMOD_CAPS) != 0);
  PushBool(L, "mode", (mod & SDL_KMOD_MODE) != 0);
  PushBool(L, "scroll_lock", (mod & SDL_KMOD_SCROLL) != 0);
}

std::optional<SDL_Scancode> ScancodeFromLua(lua_State *L, int index) {
  if (lua_type(L, index) == LUA_TNUMBER) {
    const lua_Integer scancode = lua_tointeger(L, index);
    if (scancode >= 0 && scancode < SDL_SCANCODE_COUNT) {
      return static_cast<SDL_Scancode>(scancode);
    }
    return std::nullopt;
  }

  const char *name = luaL_checkstring(L, index);
  SDL_Scancode scancode = SDL_GetScancodeFromName(name);
  if (scancode != SDL_SCANCODE_UNKNOWN) {
    return scancode;
  }

  const std::string stable = input::StableName(name);
  for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) {
    scancode = static_cast<SDL_Scancode>(i);
    if (input::StableName(SDL_GetScancodeName(scancode)) == stable) {
      return scancode;
    }
  }
  return std::nullopt;
}

std::optional<SDL_GamepadButton> GamepadButtonFromLua(lua_State *L, int index) {
  if (lua_type(L, index) == LUA_TNUMBER) {
    const lua_Integer button = lua_tointeger(L, index);
    if (button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT) {
      return static_cast<SDL_GamepadButton>(button);
    }
    return std::nullopt;
  }

  const std::string stable = input::StableName(luaL_checkstring(L, index));
  for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
    const auto button = static_cast<SDL_GamepadButton>(i);
    if (input::GamepadButtonName(button) == stable ||
        input::StableName(SDL_GetGamepadStringForButton(button)) == stable) {
      return button;
    }
  }
  return std::nullopt;
}

std::optional<SDL_GamepadAxis> GamepadAxisFromLua(lua_State *L, int index) {
  if (lua_type(L, index) == LUA_TNUMBER) {
    const lua_Integer axis = lua_tointeger(L, index);
    if (axis >= 0 && axis < SDL_GAMEPAD_AXIS_COUNT) {
      return static_cast<SDL_GamepadAxis>(axis);
    }
    return std::nullopt;
  }

  const std::string stable = input::StableName(luaL_checkstring(L, index));
  for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
    const auto axis = static_cast<SDL_GamepadAxis>(i);
    const std::string local = input::GamepadAxisName(axis);
    std::string compact = local;
    compact.erase(
        std::remove(compact.begin(), compact.end(), '_'), compact.end());
    if (local == stable ||
        input::StableName(SDL_GetGamepadStringForAxis(axis)) == stable ||
        compact == stable) {
      return axis;
    }
  }
  return std::nullopt;
}

std::optional<SDL_SensorType> SensorFromLua(lua_State *L, int index) {
  if (lua_type(L, index) == LUA_TNUMBER) {
    const lua_Integer sensor = lua_tointeger(L, index);
    if (sensor > SDL_SENSOR_INVALID && sensor < SDL_SENSOR_COUNT) {
      return static_cast<SDL_SensorType>(sensor);
    }
    return std::nullopt;
  }

  const std::string stable = input::StableName(luaL_checkstring(L, index));
  for (int i = 0; i < SDL_SENSOR_COUNT; ++i) {
    const auto sensor = static_cast<SDL_SensorType>(i);
    if (input::SensorName(sensor) == stable) {
      return sensor;
    }
  }
  if (stable == "accel")
    return SDL_SENSOR_ACCEL;
  if (stable == "gyro")
    return SDL_SENSOR_GYRO;
  return std::nullopt;
}

InputSystem *CheckInput(lua_State *L) {
  return static_cast<InputSystem *>(lua_touserdata(L, lua_upvalueindex(1)));
}

SDL_JoystickID CheckJoystickId(lua_State *L, int index) {
  return static_cast<SDL_JoystickID>(luaL_checkinteger(L, index));
}

void PushEvent(lua_State *L, const InputEvent &event) {
  lua_newtable(L);
  PushString(L, "type", event.type);
  PushInteger(L, "timestamp_ns", static_cast<lua_Integer>(event.timestamp_ns));
  if (event.has_window_id) {
    PushInteger(L, "window_id", static_cast<lua_Integer>(event.window_id));
  }
  if (event.has_keyboard_id) {
    PushInteger(L, "keyboard_id", static_cast<lua_Integer>(event.keyboard_id));
  }
  if (event.has_mouse_id) {
    PushInteger(L, "mouse_id", static_cast<lua_Integer>(event.mouse_id));
  }
  if (event.has_touch_id) {
    PushInteger(L, "touch_id", static_cast<lua_Integer>(event.touch_id));
  }
  if (event.has_finger_id) {
    PushInteger(L, "finger_id", static_cast<lua_Integer>(event.finger_id));
  }
  if (event.has_gamepad_id) {
    PushInteger(L, "gamepad_id", static_cast<lua_Integer>(event.gamepad_id));
  }
  PushString(L, "button", event.button);
  PushString(L, "axis", event.axis);
  PushString(L, "scancode", event.scancode);
  PushString(L, "key", event.key);
  PushString(L, "text", event.text);
  PushString(L, "sensor", event.sensor);
  PushString(L, "wheel_direction", event.wheel_direction);
  PushString(L, "touch_device_type", event.touch_device_type);
  if (!event.candidates.empty()) {
    PushStringArray(L, "candidates", event.candidates);
    PushInteger(L, "selected_candidate", event.selected_candidate);
    PushBool(L, "horizontal", event.horizontal);
  }
  if (!event.sensor_values.empty()) {
    PushNumberArray(L, "values", event.sensor_values);
  }
  if (event.start != 0 || event.length != 0 || event.type == "text_editing") {
    PushInteger(L, "start", event.start);
    PushInteger(L, "length", event.length);
  }
  if (event.has_position) {
    PushNumber(L, "x", event.x);
    PushNumber(L, "y", event.y);
    PushNumber(L, "raw_x", event.raw_x);
    PushNumber(L, "raw_y", event.raw_y);
    PushBool(L, "in_bounds", event.in_bounds);
  }
  if (event.has_delta) {
    PushNumber(L, "dx", event.dx);
    PushNumber(L, "dy", event.dy);
  }
  if (event.has_normalized_position) {
    PushNumber(L, "normalized_x", event.normalized_x);
    PushNumber(L, "normalized_y", event.normalized_y);
  }
  if (event.has_pressure) {
    PushNumber(L, "pressure", event.pressure);
  }
  if (event.type == "mouse_wheel") {
    PushNumber(L, "wheel_x", event.wheel_x);
    PushNumber(L, "wheel_y", event.wheel_y);
    PushInteger(L, "integer_x", event.integer_x);
    PushInteger(L, "integer_y", event.integer_y);
  }
  if (event.type.rfind("gamepad_touchpad_", 0) == 0) {
    PushInteger(L, "touchpad", event.touchpad);
    PushInteger(L, "finger", event.finger);
  }
  if (event.type == "gamepad_axis") {
    PushInteger(L, "value", event.value);
    PushNumber(L, "normalized_value", event.normalized_value);
  }
  if (event.type == "key_down" || event.type == "key_up") {
    PushInteger(L, "raw", event.raw);
    PushInteger(L, "modifiers_mask", event.modifiers);
    PushString(L, "modifiers",
        input::ModifiersName(static_cast<SDL_Keymod>(event.modifiers)));
    PushBool(L, "down", event.down);
    PushBool(L, "repeat", event.repeat);
  }
  if (event.type == "mouse_button_down" || event.type == "mouse_button_up") {
    PushBool(L, "down", event.down);
    PushInteger(L, "clicks", event.clicks);
  }
  if (event.type == "mouse_motion") {
    PushInteger(L, "state", event.state);
  }
  if (event.type == "gamepad_button_down" ||
      event.type == "gamepad_button_up") {
    PushBool(L, "down", event.down);
  }
}

int L_PollEvents(lua_State *L) {
  auto *input = CheckInput(L);
  lua_createtable(L, static_cast<int>(input->events().size()), 0);
  int index = 1;
  for (const auto &event : input->events()) {
    PushEvent(L, event);
    lua_rawseti(L, -2, index++);
  }
  input->ClearEvents();
  return 1;
}

int L_IsKeyDown(lua_State *L) {
  const auto scancode = ScancodeFromLua(L, 1);
  if (!scancode) {
    lua_pushboolean(L, false);
    return 1;
  }
  int count = 0;
  const bool *state = SDL_GetKeyboardState(&count);
  lua_pushboolean(
      L, state && *scancode >= 0 && *scancode < count && state[*scancode]);
  return 1;
}

int L_Modifiers(lua_State *L) {
  PushModifiers(L, SDL_GetModState());
  return 1;
}

int L_StartTextInput(lua_State *L) {
  InputSystem *input = CheckInput(L);
  if (!input->window()) {
    lua_pushboolean(L, false);
    return 1;
  }
  lua_pushboolean(L, SDL_StartTextInput(input->window()));
  return 1;
}

int L_StopTextInput(lua_State *L) {
  InputSystem *input = CheckInput(L);
  if (!input->window()) {
    lua_pushboolean(L, false);
    return 1;
  }
  lua_pushboolean(L, SDL_StopTextInput(input->window()));
  return 1;
}

int L_TextInputActive(lua_State *L) {
  InputSystem *input = CheckInput(L);
  lua_pushboolean(
      L, input->window() ? SDL_TextInputActive(input->window()) : false);
  return 1;
}

int L_MousePosition(lua_State *L) {
  InputSystem *input = CheckInput(L);
  float x = 0.0f;
  float y = 0.0f;
  const SDL_MouseButtonFlags buttons = SDL_GetMouseState(&x, &y);
  double pixel_x = x;
  double pixel_y = y;
  input->ConvertWindowPoint(pixel_x, pixel_y);
  lua_newtable(L);
  PushNumber(L, "x", pixel_x);
  PushNumber(L, "y", pixel_y);
  PushNumber(L, "raw_x", x);
  PushNumber(L, "raw_y", y);
  PushInteger(L, "buttons_mask", buttons);
  return 1;
}

int L_MouseButtons(lua_State *L) {
  float x = 0.0f;
  float y = 0.0f;
  const SDL_MouseButtonFlags buttons = SDL_GetMouseState(&x, &y);
  lua_newtable(L);
  PushInteger(L, "mask", buttons);
  PushBool(L, "left", (buttons & SDL_BUTTON_LMASK) != 0);
  PushBool(L, "middle", (buttons & SDL_BUTTON_MMASK) != 0);
  PushBool(L, "right", (buttons & SDL_BUTTON_RMASK) != 0);
  PushBool(L, "x1", (buttons & SDL_BUTTON_X1MASK) != 0);
  PushBool(L, "x2", (buttons & SDL_BUTTON_X2MASK) != 0);
  return 1;
}

int L_IsMouseButtonDown(lua_State *L) {
  const auto button = MouseButtonFromLua(L, 1);
  if (!button) {
    lua_pushboolean(L, false);
    return 1;
  }
  float x = 0.0f;
  float y = 0.0f;
  const SDL_MouseButtonFlags buttons = SDL_GetMouseState(&x, &y);
  lua_pushboolean(L, (buttons & SDL_BUTTON_MASK(*button)) != 0);
  return 1;
}

int L_SetRelativeMouseMode(lua_State *L) {
  lua_pushboolean(L, CheckInput(L)->SetRelativeMouseMode(lua_toboolean(L, 1)));
  return 1;
}

int L_RelativeMouseMode(lua_State *L) {
  lua_pushboolean(L, CheckInput(L)->RelativeMouseMode());
  return 1;
}

int L_ShowCursor(lua_State *L) {
  const bool show = lua_gettop(L) < 1 || lua_toboolean(L, 1);
  lua_pushboolean(L, show ? SDL_ShowCursor() : SDL_HideCursor());
  return 1;
}

int L_CaptureMouse(lua_State *L) {
  lua_pushboolean(L, SDL_CaptureMouse(lua_toboolean(L, 1)));
  return 1;
}

int L_TouchDevices(lua_State *L) {
  int count = 0;
  SDL_TouchID *ids = SDL_GetTouchDevices(&count);
  lua_newtable(L);
  if (!ids) {
    return 1;
  }
  for (int i = 0; i < count; ++i) {
    lua_newtable(L);
    PushInteger(L, "id", static_cast<lua_Integer>(ids[i]));
    const char *name = SDL_GetTouchDeviceName(ids[i]);
    if (name) {
      lua_pushstring(L, name);
      lua_setfield(L, -2, "name");
    }
    PushString(
        L, "type", input::TouchDeviceTypeName(SDL_GetTouchDeviceType(ids[i])));
    lua_rawseti(L, -2, i + 1);
  }
  SDL_free(ids);
  return 1;
}

int L_TouchFingers(lua_State *L) {
  const auto touch_id = static_cast<SDL_TouchID>(luaL_checkinteger(L, 1));
  int count = 0;
  SDL_Finger **fingers = SDL_GetTouchFingers(touch_id, &count);
  lua_newtable(L);
  if (!fingers) {
    return 1;
  }
  for (int i = 0; i < count; ++i) {
    SDL_Finger *finger = fingers[i];
    lua_newtable(L);
    PushInteger(L, "id", static_cast<lua_Integer>(finger->id));
    PushNumber(L, "normalized_x", finger->x);
    PushNumber(L, "normalized_y", finger->y);
    PushNumber(L, "pressure", finger->pressure);
    lua_rawseti(L, -2, i + 1);
  }
  SDL_free(fingers);
  return 1;
}

int L_Gamepads(lua_State *L) {
  InputSystem *input = CheckInput(L);
  input->RefreshGamepads();
  lua_newtable(L);
  int out_i = 1;
  for (const auto &[id, gamepad] : input->gamepads()) {
    if (!gamepad) {
      continue;
    }
    lua_newtable(L);
    PushInteger(L, "id", static_cast<lua_Integer>(id));
    const char *name = SDL_GetGamepadName(gamepad);
    if (name) {
      lua_pushstring(L, name);
      lua_setfield(L, -2, "name");
    }
    PushString(L, "type", input::GamepadTypeName(SDL_GetGamepadType(gamepad)));
    PushInteger(L, "player_index", SDL_GetGamepadPlayerIndex(gamepad));
    PushInteger(L, "touchpads", SDL_GetNumGamepadTouchpads(gamepad));
    lua_rawseti(L, -2, out_i++);
  }
  return 1;
}

int L_GamepadAxis(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  const auto axis = GamepadAxisFromLua(L, 2);
  if (!gamepad || !axis) {
    lua_pushnil(L);
    return 1;
  }
  const Sint16 value = SDL_GetGamepadAxis(gamepad, *axis);
  lua_newtable(L);
  PushInteger(L, "value", value);
  PushNumber(L, "normalized_value", input::NormalizeGamepadAxis(*axis, value));
  return 1;
}

int L_GamepadButtonDown(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  const auto button = GamepadButtonFromLua(L, 2);
  lua_pushboolean(
      L, gamepad && button && SDL_GetGamepadButton(gamepad, *button));
  return 1;
}

int L_GamepadButtons(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  lua_newtable(L);
  if (!gamepad) {
    return 1;
  }
  for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
    const auto button = static_cast<SDL_GamepadButton>(i);
    const std::string name = input::GamepadButtonName(button);
    if (!name.empty()) {
      lua_pushboolean(L, SDL_GetGamepadButton(gamepad, button));
      lua_setfield(L, -2, name.c_str());
    }
  }
  return 1;
}

int L_RumbleGamepad(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  if (!gamepad) {
    lua_pushboolean(L, false);
    return 1;
  }
  const auto low = static_cast<Uint16>(luaL_checkinteger(L, 2));
  const auto high = static_cast<Uint16>(luaL_checkinteger(L, 3));
  const auto duration = static_cast<Uint32>(luaL_checkinteger(L, 4));
  lua_pushboolean(L, SDL_RumbleGamepad(gamepad, low, high, duration));
  return 1;
}

int L_RumbleGamepadTriggers(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  if (!gamepad) {
    lua_pushboolean(L, false);
    return 1;
  }
  const auto left = static_cast<Uint16>(luaL_checkinteger(L, 2));
  const auto right = static_cast<Uint16>(luaL_checkinteger(L, 3));
  const auto duration = static_cast<Uint32>(luaL_checkinteger(L, 4));
  lua_pushboolean(L, SDL_RumbleGamepadTriggers(gamepad, left, right, duration));
  return 1;
}

int L_SetGamepadLed(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  if (!gamepad) {
    lua_pushboolean(L, false);
    return 1;
  }
  const auto r = static_cast<Uint8>(luaL_checkinteger(L, 2));
  const auto g = static_cast<Uint8>(luaL_checkinteger(L, 3));
  const auto b = static_cast<Uint8>(luaL_checkinteger(L, 4));
  lua_pushboolean(L, SDL_SetGamepadLED(gamepad, r, g, b));
  return 1;
}

int L_SetGamepadSensorEnabled(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  const auto sensor = SensorFromLua(L, 2);
  if (!gamepad || !sensor) {
    lua_pushboolean(L, false);
    return 1;
  }
  lua_pushboolean(
      L, SDL_SetGamepadSensorEnabled(gamepad, *sensor, lua_toboolean(L, 3)));
  return 1;
}

int L_GamepadSensorData(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  const auto sensor = SensorFromLua(L, 2);
  lua_newtable(L);
  if (!gamepad || !sensor) {
    return 1;
  }
  float values[3] = {};
  if (!SDL_GetGamepadSensorData(gamepad, *sensor, values, 3)) {
    return 1;
  }
  for (int i = 0; i < 3; ++i) {
    lua_pushnumber(L, values[i]);
    lua_rawseti(L, -2, i + 1);
  }
  return 1;
}

int L_GamepadTouchpads(lua_State *L) {
  SDL_Gamepad *gamepad = CheckInput(L)->FindGamepad(CheckJoystickId(L, 1));
  lua_newtable(L);
  if (!gamepad) {
    return 1;
  }
  const int touchpad_count = SDL_GetNumGamepadTouchpads(gamepad);
  for (int touchpad = 0; touchpad < touchpad_count; ++touchpad) {
    lua_newtable(L);
    const int finger_count =
        SDL_GetNumGamepadTouchpadFingers(gamepad, touchpad);
    PushInteger(L, "finger_count", finger_count);
    lua_newtable(L);
    for (int finger = 0; finger < finger_count; ++finger) {
      bool down = false;
      float x = 0.0f;
      float y = 0.0f;
      float pressure = 0.0f;
      SDL_GetGamepadTouchpadFinger(
          gamepad, touchpad, finger, &down, &x, &y, &pressure);
      lua_newtable(L);
      PushBool(L, "down", down);
      PushNumber(L, "normalized_x", x);
      PushNumber(L, "normalized_y", y);
      PushNumber(L, "pressure", pressure);
      lua_rawseti(L, -2, finger + 1);
    }
    lua_setfield(L, -2, "fingers");
    lua_rawseti(L, -2, touchpad + 1);
  }
  return 1;
}

} // namespace

void Bind(lua_State *L, InputSystem &input) {
  lua_newtable(L);

  struct Entry {
    const char *name;
    lua_CFunction fn;
  };
  constexpr std::array entries{
      Entry{"poll_events", &L_PollEvents},
      Entry{"is_key_down", &L_IsKeyDown},
      Entry{"modifiers", &L_Modifiers},
      Entry{"start_text_input", &L_StartTextInput},
      Entry{"stop_text_input", &L_StopTextInput},
      Entry{"text_input_active", &L_TextInputActive},
      Entry{"mouse_position", &L_MousePosition},
      Entry{"mouse_buttons", &L_MouseButtons},
      Entry{"is_mouse_button_down", &L_IsMouseButtonDown},
      Entry{"set_relative_mouse_mode", &L_SetRelativeMouseMode},
      Entry{"relative_mouse_mode", &L_RelativeMouseMode},
      Entry{"show_cursor", &L_ShowCursor},
      Entry{"capture_mouse", &L_CaptureMouse},
      Entry{"touch_devices", &L_TouchDevices},
      Entry{"touch_fingers", &L_TouchFingers},
      Entry{"gamepads", &L_Gamepads},
      Entry{"gamepad_axis", &L_GamepadAxis},
      Entry{"gamepad_button_down", &L_GamepadButtonDown},
      Entry{"gamepad_buttons", &L_GamepadButtons},
      Entry{"rumble_gamepad", &L_RumbleGamepad},
      Entry{"rumble_gamepad_triggers", &L_RumbleGamepadTriggers},
      Entry{"set_gamepad_led", &L_SetGamepadLed},
      Entry{"set_gamepad_sensor_enabled", &L_SetGamepadSensorEnabled},
      Entry{"gamepad_sensor_data", &L_GamepadSensorData},
      Entry{"gamepad_touchpads", &L_GamepadTouchpads},
  };

  for (const Entry &entry : entries) {
    lua_pushlightuserdata(L, &input);
    lua_pushcclosure(L, entry.fn, 1);
    lua_setfield(L, -2, entry.name);
  }
  lua_setfield(L, -2, "input");
}

} // namespace luna::lua_input
