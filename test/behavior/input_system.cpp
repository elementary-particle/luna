#include "input/input_system.h"
#include "input/lua_input.h"
#include "lua/util.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_touch.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

namespace {

struct LuaCloser {
  void operator()(lua_State *L) const {
    if (L) {
      lua_close(L);
    }
  }
};

using LuaState = std::unique_ptr<lua_State, LuaCloser>;

LuaState MakeLuaWithInput(luna::InputSystem &input) {
  LuaState L(luaL_newstate());
  assert(L);
  lua_newtable(L.get());
  luna::lua_input::Bind(L.get(), input);
  lua_getfield(L.get(), -1, "poll_events");
  assert(lua_isnil(L.get(), -1));
  lua_pop(L.get(), 1);
  lua_setglobal(L.get(), "luna");
  return L;
}

void PollInput(lua_State *L) {
  lua_getglobal(L, "luna");
  lua_getfield(L, -1, "input");
  lua_getfield(L, -1, "poll_events");
  assert(lua_pcall(L, 0, 1, 0) == LUA_OK);
  lua_remove(L, -2);
  lua_remove(L, -2);
}

std::string FieldString(lua_State *L, int index, const char *field) {
  lua_getfield(L, index, field);
  const char *value = lua_tostring(L, -1);
  std::string out = value ? value : "";
  lua_pop(L, 1);
  return out;
}

lua_Number FieldNumber(lua_State *L, int index, const char *field) {
  lua_getfield(L, index, field);
  lua_Number out = lua_tonumber(L, -1);
  lua_pop(L, 1);
  return out;
}

bool FieldBool(lua_State *L, int index, const char *field) {
  lua_getfield(L, index, field);
  bool out = lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return out;
}

void TestRichEvents() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto L = MakeLuaWithInput(input);

  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.common.timestamp = 123;
  key.key.windowID = 7;
  key.key.which = 42;
  key.key.scancode = SDL_SCANCODE_A;
  key.key.key = SDLK_A;
  key.key.mod = SDL_KMOD_LSHIFT;
  key.key.raw = 30;
  key.key.down = true;
  key.key.repeat = true;
  input.HandleEvent(key);

  SDL_Event mouse{};
  mouse.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  mouse.common.timestamp = 456;
  mouse.button.windowID = 7;
  mouse.button.which = 3;
  mouse.button.button = SDL_BUTTON_LEFT;
  mouse.button.down = true;
  mouse.button.clicks = 2;
  mouse.button.x = 100.0f;
  mouse.button.y = 50.0f;
  input.HandleEvent(mouse);

  SDL_Event touch{};
  touch.type = SDL_EVENT_FINGER_MOTION;
  touch.common.timestamp = 789;
  touch.tfinger.windowID = 7;
  touch.tfinger.touchID = 11;
  touch.tfinger.fingerID = 12;
  touch.tfinger.x = 0.5f;
  touch.tfinger.y = 0.25f;
  touch.tfinger.dx = 0.1f;
  touch.tfinger.dy = -0.2f;
  touch.tfinger.pressure = 0.75f;
  input.HandleEvent(touch);

  PollInput(L.get());
  assert(lua_objlen(L.get(), -1) == 3);

  lua_rawgeti(L.get(), -1, 1);
  assert(FieldString(L.get(), -1, "type") == "key_down");
  assert(FieldString(L.get(), -1, "scancode") == "a");
  assert(FieldString(L.get(), -1, "key") == "a");
  assert(FieldBool(L.get(), -1, "repeat"));
  lua_pop(L.get(), 1);

  lua_rawgeti(L.get(), -1, 2);
  assert(FieldString(L.get(), -1, "type") == "mouse_button_down");
  assert(FieldString(L.get(), -1, "button") == "left");
  assert(FieldNumber(L.get(), -1, "x") == 100.0);
  assert(FieldNumber(L.get(), -1, "y") == 50.0);
  lua_pop(L.get(), 1);

  lua_rawgeti(L.get(), -1, 3);
  assert(FieldString(L.get(), -1, "type") == "finger_motion");
  assert(FieldNumber(L.get(), -1, "x") == 640.0);
  assert(FieldNumber(L.get(), -1, "y") == 180.0);
  assert(FieldNumber(L.get(), -1, "pressure") > 0.74);
  lua_pop(L.get(), 2);
}

void TestPlayerNavigationKeys() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto L = MakeLuaWithInput(input);
  const struct {
    SDL_Scancode scancode;
    const char *name;
  } keys[] = {
      {SDL_SCANCODE_1, "1"},
      {SDL_SCANCODE_RETURN, "return"},
      {SDL_SCANCODE_SPACE, "space"},
      {SDL_SCANCODE_ESCAPE, "escape"},
      {SDL_SCANCODE_LEFT, "left"},
      {SDL_SCANCODE_RIGHT, "right"},
      {SDL_SCANCODE_PAGEUP, "pageup"},
      {SDL_SCANCODE_PAGEDOWN, "pagedown"},
      {SDL_SCANCODE_KP_ENTER, "keypad_enter"},
  };
  for (const auto &key : keys) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = key.scancode;
    event.key.down = true;
    input.HandleEvent(event);
    PollInput(L.get());
    assert(lua_objlen(L.get(), -1) == 1);
    lua_rawgeti(L.get(), -1, 1);
    assert(FieldString(L.get(), -1, "type") == "key_down");
    assert(FieldString(L.get(), -1, "scancode") == key.name);
    lua_pop(L.get(), 2);
  }
}

void TestQuitAndMouseEvents() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto L = MakeLuaWithInput(input);

  SDL_Event quit{};
  quit.type = SDL_EVENT_QUIT;
  input.HandleEvent(quit);

  SDL_Event mouse{};
  mouse.type = SDL_EVENT_MOUSE_BUTTON_UP;
  mouse.button.button = SDL_BUTTON_LEFT;
  mouse.button.x = 11.0f;
  mouse.button.y = 22.0f;
  input.HandleEvent(mouse);

  PollInput(L.get());
  assert(lua_objlen(L.get(), -1) == 2);
  lua_rawgeti(L.get(), -1, 1);
  assert(FieldString(L.get(), -1, "type") == "quit");
  lua_pop(L.get(), 1);
  lua_rawgeti(L.get(), -1, 2);
  assert(FieldString(L.get(), -1, "type") == "mouse_button_up");
  assert(FieldString(L.get(), -1, "button") == "left");
  assert(FieldNumber(L.get(), -1, "x") == 11.0);
  assert(FieldNumber(L.get(), -1, "y") == 22.0);
  lua_pop(L.get(), 2);
}

void TestTouchPixelCoordinates() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto L = MakeLuaWithInput(input);
  // Portrait letterboxing, landscape pillarboxing, high DPI, and an exact fit.
  for (auto size : {std::pair{1080, 2340}, std::pair{2340, 1080},
           std::pair{2160, 4680}, std::pair{1440, 2560}}) {
    window.pixel_width = size.first;
    window.pixel_height = size.second;
    for (auto type : {SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_MOTION,
             SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_CANCELED}) {
      for (auto point : {std::pair{180.0, 250.0}, std::pair{540.0, 1030.0},
               std::pair{-10.0, -20.0}, std::pair{730.0, 1300.0}}) {
        SDL_Event touch{};
        touch.type = type;
        touch.tfinger.x = point.first / size.first;
        touch.tfinger.y = point.second / size.second;
        touch.tfinger.dx = 0.125f;
        touch.tfinger.dy = -0.25f;
        input.HandleEvent(touch);
        PollInput(L.get());
        lua_rawgeti(L.get(), -1, 1);
        assert(std::abs(FieldNumber(L.get(), -1, "x") - point.first) < 0.001);
        assert(std::abs(FieldNumber(L.get(), -1, "y") - point.second) < 0.001);
        assert(FieldBool(L.get(), -1, "in_bounds") ==
            (point.first >= 0 && point.first < size.first &&
                point.second >= 0 && point.second < size.second));
        assert(FieldNumber(L.get(), -1, "normalized_x") == touch.tfinger.x);
        assert(FieldNumber(L.get(), -1, "normalized_y") == touch.tfinger.y);
        // Relative motion uses the same physical pixel units.
        assert(FieldNumber(L.get(), -1, "dx") == size.first * 0.125);
        assert(FieldNumber(L.get(), -1, "dy") == size.second * -0.25);
        lua_pop(L.get(), 2);
      }
    }
  }
}

void TestPhysicalSizeAndPolling() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto L = MakeLuaWithInput(input);
  window.pixel_width = 640;
  window.pixel_height = 360;

  SDL_Event touch{};
  touch.type = SDL_EVENT_FINGER_DOWN;
  touch.tfinger.x = 0.5f;
  touch.tfinger.y = 0.25f;
  input.HandleEvent(touch);

  PollInput(L.get());
  assert(lua_objlen(L.get(), -1) == 1);
  lua_rawgeti(L.get(), -1, 1);
  assert(FieldNumber(L.get(), -1, "x") == 320.0);
  assert(FieldNumber(L.get(), -1, "y") == 90.0);
  lua_pop(L.get(), 2);

  PollInput(L.get());
  assert(lua_objlen(L.get(), -1) == 0);
  lua_pop(L.get(), 1);
}

void TestWindowChanges() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto L = MakeLuaWithInput(input);
  for (const auto type :
      {SDL_EVENT_WINDOW_RESIZED, SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED,
          SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED}) {
    SDL_Event event{};
    event.type = type;
    event.window.windowID = 7;
    input.HandleEvent(event);
    assert(input.HasEvents());
    PollInput(L.get());
    assert(lua_objlen(L.get(), -1) == 1);
    lua_rawgeti(L.get(), -1, 1);
    assert(FieldString(L.get(), -1, "type") == "window_changed");
    assert(FieldNumber(L.get(), -1, "window_id") == 7);
    lua_pop(L.get(), 2);
    assert(!input.HasEvents());
  }
  for (auto type : {SDL_EVENT_WINDOW_EXPOSED, SDL_EVENT_WINDOW_RESTORED,
           SDL_EVENT_DID_ENTER_FOREGROUND}) {
    SDL_Event event{};
    event.type = type;
    input.HandleEvent(event);
    PollInput(L.get());
    lua_rawgeti(L.get(), -1, 1);
    assert(FieldString(L.get(), -1, "type") == "window_redraw");
    lua_pop(L.get(), 2);
  }
}

void TestDensityAndGamepadValues() {
  luna::WindowState window{
      .pixel_width = 800, .pixel_height = 600, .pixel_density = 2.0f};
  luna::InputSystem input(window);
  auto state = MakeLuaWithInput(input);
  SDL_Event mouse{};
  mouse.type = SDL_EVENT_MOUSE_MOTION;
  mouse.motion.x = 50;
  mouse.motion.y = 75;
  mouse.motion.xrel = -2;
  mouse.motion.yrel = 3;
  input.HandleEvent(mouse);
  SDL_Event touch{};
  touch.type = SDL_EVENT_FINGER_DOWN;
  touch.tfinger.x = 0.125f;
  touch.tfinger.y = 0.25f;
  input.HandleEvent(touch);
  SDL_Event axis{};
  axis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
  axis.gaxis.which = 42;
  axis.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTX;
  axis.gaxis.value = -32768;
  input.HandleEvent(axis);
  assert(input.events().size() == 3);
  assert(input.events()[0].x == 100 && input.events()[0].y == 150);
  assert(input.events()[0].dx == -4 && input.events()[0].dy == 6);
  assert(input.events()[1].raw_x == 50 && input.events()[1].raw_y == 75);
  assert(input.events()[2].normalized_value == -1);

  PollInput(state.get());
  assert(!input.HasEvents());
  lua_rawgeti(state.get(), -1, 3);
  assert(FieldString(state.get(), -1, "axis") == "left_x");
  assert(FieldNumber(state.get(), -1, "gamepad_id") == 42);
  assert(FieldNumber(state.get(), -1, "normalized_value") == -1);
  lua_pop(state.get(), 2);
}

void TestTouchAndMouseStayIndependent() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  auto state = MakeLuaWithInput(input);
  SDL_Event touch{};
  touch.type = SDL_EVENT_FINGER_DOWN;
  touch.tfinger.touchID = 11;
  touch.tfinger.fingerID = 12;
  touch.tfinger.x = 0.5f;
  touch.tfinger.y = 0.5f;
  SDL_Event mouse{};
  mouse.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  mouse.button.which = 3;
  mouse.button.button = SDL_BUTTON_LEFT;
  mouse.button.down = true;
  mouse.button.x = 640;
  mouse.button.y = 360;

  SDL_Event simulated_mouse = mouse;
  simulated_mouse.button.which = SDL_TOUCH_MOUSEID;
  input.HandleEvent(simulated_mouse);
  input.HandleEvent(touch);
  PollInput(state.get());
  assert(lua_objlen(state.get(), -1) == 1);
  lua_rawgeti(state.get(), -1, 1);
  assert(FieldString(state.get(), -1, "type") == "finger_down");
  assert(FieldNumber(state.get(), -1, "touch_id") == 11);
  assert(FieldNumber(state.get(), -1, "finger_id") == 12);
  lua_pop(state.get(), 2);

  simulated_mouse.type = SDL_EVENT_MOUSE_BUTTON_UP;
  simulated_mouse.button.down = false;
  input.HandleEvent(simulated_mouse);
  assert(!input.HasEvents());

  input.HandleEvent(mouse);
  SDL_Event simulated_touch = touch;
  simulated_touch.tfinger.touchID = SDL_MOUSE_TOUCHID;
  for (auto type : {SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_MOTION,
           SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_CANCELED}) {
    simulated_touch.type = type;
    input.HandleEvent(simulated_touch);
  }
  touch.type = SDL_EVENT_FINGER_UP;
  input.HandleEvent(touch);
  mouse.type = SDL_EVENT_MOUSE_BUTTON_UP;
  mouse.button.down = false;
  input.HandleEvent(mouse);
  PollInput(state.get());
  assert(lua_objlen(state.get(), -1) == 3);
  lua_rawgeti(state.get(), -1, 1);
  assert(FieldString(state.get(), -1, "type") == "mouse_button_down");
  assert(FieldNumber(state.get(), -1, "mouse_id") == 3);
  lua_pop(state.get(), 1);
  lua_rawgeti(state.get(), -1, 2);
  assert(FieldString(state.get(), -1, "type") == "finger_up");
  lua_pop(state.get(), 1);
  lua_rawgeti(state.get(), -1, 3);
  assert(FieldString(state.get(), -1, "type") == "mouse_button_up");
  lua_pop(state.get(), 2);
}

void TestSimulatedMouseEventsAreIgnored() {
  luna::WindowState window{.pixel_width = 1280, .pixel_height = 720};
  luna::InputSystem input(window);
  SDL_Event device{};
  device.mdevice.which = SDL_TOUCH_MOUSEID;
  device.type = SDL_EVENT_MOUSE_ADDED;
  input.HandleEvent(device);
  device.type = SDL_EVENT_MOUSE_REMOVED;
  input.HandleEvent(device);
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.which = SDL_TOUCH_MOUSEID;
  input.HandleEvent(motion);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.which = SDL_TOUCH_MOUSEID;
  input.HandleEvent(wheel);
  assert(!input.HasEvents());

  motion.motion.which = 0;
  wheel.wheel.which = 0;
  input.HandleEvent(motion);
  input.HandleEvent(wheel);
  assert(input.events().size() == 2);
  assert(input.events()[0].type == "mouse_motion");
  assert(input.events()[1].type == "mouse_wheel");
}

} // namespace

int main() {
  TestWindowChanges();
  TestRichEvents();
  TestPlayerNavigationKeys();
  TestQuitAndMouseEvents();
  TestPhysicalSizeAndPolling();
  TestTouchPixelCoordinates();
  TestDensityAndGamepadValues();
  TestTouchAndMouseStayIndependent();
  TestSimulatedMouseEventsAreIgnored();
  return 0;
}
