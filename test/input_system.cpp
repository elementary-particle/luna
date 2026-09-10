#include "headless_renderer.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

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

LuaState MakeLuaWithInput(luna::test::HeadlessRenderer *renderer) {
  LuaState L(luaL_newstate());
  assert(L);
  lua_newtable(L.get());
  assert(renderer->Init());
  renderer->BindLua(L.get());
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
  luna::test::HeadlessRenderer renderer;
  auto L = MakeLuaWithInput(&renderer);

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
  renderer.InjectEvent(key);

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
  renderer.InjectEvent(mouse);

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
  renderer.InjectEvent(touch);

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
  luna::test::HeadlessRenderer renderer;
  auto L = MakeLuaWithInput(&renderer);
  const struct {
    SDL_Scancode scancode;
    const char *name;
  } keys[] = {
      {SDL_SCANCODE_1, "1"}, {SDL_SCANCODE_RETURN, "return"},
      {SDL_SCANCODE_SPACE, "space"}, {SDL_SCANCODE_ESCAPE, "escape"},
      {SDL_SCANCODE_LEFT, "left"}, {SDL_SCANCODE_RIGHT, "right"},
      {SDL_SCANCODE_PAGEUP, "pageup"}, {SDL_SCANCODE_PAGEDOWN, "pagedown"},
      {SDL_SCANCODE_KP_ENTER, "keypad_enter"},
  };
  for (const auto &key : keys) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = key.scancode;
    event.key.down = true;
    renderer.InjectEvent(event);
    PollInput(L.get());
    assert(lua_objlen(L.get(), -1) == 1);
    lua_rawgeti(L.get(), -1, 1);
    assert(FieldString(L.get(), -1, "type") == "key_down");
    assert(FieldString(L.get(), -1, "scancode") == key.name);
    lua_pop(L.get(), 2);
  }
}

void TestQuitAndMouseEvents() {
  luna::test::HeadlessRenderer renderer;
  auto L = MakeLuaWithInput(&renderer);

  SDL_Event quit{};
  quit.type = SDL_EVENT_QUIT;
  renderer.InjectEvent(quit);

  SDL_Event mouse{};
  mouse.type = SDL_EVENT_MOUSE_BUTTON_UP;
  mouse.button.button = SDL_BUTTON_LEFT;
  mouse.button.x = 11.0f;
  mouse.button.y = 22.0f;
  renderer.InjectEvent(mouse);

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

void TestTouchViewportMapping() {
  luna::test::HeadlessRenderer renderer;
  auto L = MakeLuaWithInput(&renderer);
  assert(renderer.SetWindowSize(720, 1280));
  // Portrait letterboxing, landscape pillarboxing, high DPI, and an exact fit.
  for (auto size : {std::pair{1080, 2340}, std::pair{2340, 1080},
           std::pair{2160, 4680}, std::pair{1440, 2560}}) {
    renderer.SetPixelSize(size.first, size.second);
    const double scale = std::min(size.first / 720.0, size.second / 1280.0);
    const double left = (size.first - 720 * scale) / 2;
    const double top = (size.second - 1280 * scale) / 2;
    for (auto type : {SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_MOTION,
             SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_CANCELED}) {
      for (auto point : {std::pair{180.0, 250.0}, std::pair{540.0, 1030.0},
               std::pair{-10.0, -20.0}, std::pair{730.0, 1300.0}}) {
        SDL_Event touch{};
        touch.type = type;
        touch.tfinger.x = (left + point.first * scale) / size.first;
        touch.tfinger.y = (top + point.second * scale) / size.second;
        touch.tfinger.dx = 0.125f;
        touch.tfinger.dy = -0.25f;
        renderer.InjectEvent(touch);
        PollInput(L.get());
        lua_rawgeti(L.get(), -1, 1);
        assert(std::abs(FieldNumber(L.get(), -1, "x") - point.first) < 0.001);
        assert(std::abs(FieldNumber(L.get(), -1, "y") - point.second) < 0.001);
        assert(FieldBool(L.get(), -1, "in_bounds") ==
            (point.first >= 0 && point.first <= 720 && point.second >= 0 && point.second <= 1280));
        assert(FieldNumber(L.get(), -1, "normalized_x") == touch.tfinger.x);
        assert(FieldNumber(L.get(), -1, "normalized_y") == touch.tfinger.y);
        // Preserve SDL's normalized relative-motion API.
        assert(FieldNumber(L.get(), -1, "dx") == 0.125);
        assert(FieldNumber(L.get(), -1, "dy") == -0.25);
        lua_pop(L.get(), 2);
      }
    }
  }
}

void TestLogicalSizeAndPolling() {
  luna::test::HeadlessRenderer renderer;
  auto L = MakeLuaWithInput(&renderer);
  assert(renderer.SetWindowSize(640, 360));
  assert(!renderer.SetWindowSize(0, 360));
  assert(renderer.BeginFrame(L.get()));

  SDL_Event touch{};
  touch.type = SDL_EVENT_FINGER_DOWN;
  touch.tfinger.x = 0.5f;
  touch.tfinger.y = 0.25f;
  renderer.InjectEvent(touch);

  PollInput(L.get());
  assert(lua_objlen(L.get(), -1) == 1);
  lua_rawgeti(L.get(), -1, 1);
  assert(FieldNumber(L.get(), -1, "x") == 320.0);
  assert(FieldNumber(L.get(), -1, "y") == 90.0);
  lua_pop(L.get(), 2);

  PollInput(L.get());
  assert(lua_objlen(L.get(), -1) == 0);
  lua_pop(L.get(), 1);
  assert(renderer.EndFrame());
  renderer.ReleaseLua(L.get());
  renderer.Fini();
}

} // namespace

int main() {
  TestRichEvents();
  TestPlayerNavigationKeys();
  TestQuitAndMouseEvents();
  TestLogicalSizeAndPolling();
  TestTouchViewportMapping();
  return 0;
}
