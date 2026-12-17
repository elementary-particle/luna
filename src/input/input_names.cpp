#include "input/input_names.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace luna::input {

std::string StableName(const char *name) {
  if (!name || !*name) {
    return {};
  }
  std::string out;
  bool last_separator = false;
  for (const unsigned char ch : std::string(name)) {
    if (std::isalnum(ch)) {
      out.push_back(static_cast<char>(std::tolower(ch)));
      last_separator = false;
    } else if (!last_separator) {
      out.push_back('_');
      last_separator = true;
    }
  }
  while (!out.empty() && out.back() == '_') {
    out.pop_back();
  }
  return out;
}

const char *MouseButtonName(Uint8 button) {
  switch (button) {
  case SDL_BUTTON_LEFT:
    return "left";
  case SDL_BUTTON_MIDDLE:
    return "middle";
  case SDL_BUTTON_RIGHT:
    return "right";
  case SDL_BUTTON_X1:
    return "x1";
  case SDL_BUTTON_X2:
    return "x2";
  default:
    return "";
  }
}

std::string ModifiersName(SDL_Keymod mod) {
  std::vector<std::string> names;
  if (mod & SDL_KMOD_LSHIFT)
    names.push_back("left_shift");
  if (mod & SDL_KMOD_RSHIFT)
    names.push_back("right_shift");
  if (mod & SDL_KMOD_LCTRL)
    names.push_back("left_ctrl");
  if (mod & SDL_KMOD_RCTRL)
    names.push_back("right_ctrl");
  if (mod & SDL_KMOD_LALT)
    names.push_back("left_alt");
  if (mod & SDL_KMOD_RALT)
    names.push_back("right_alt");
  if (mod & SDL_KMOD_LGUI)
    names.push_back("left_gui");
  if (mod & SDL_KMOD_RGUI)
    names.push_back("right_gui");
  if (mod & SDL_KMOD_NUM)
    names.push_back("num_lock");
  if (mod & SDL_KMOD_CAPS)
    names.push_back("caps_lock");
  if (mod & SDL_KMOD_MODE)
    names.push_back("mode");
  if (mod & SDL_KMOD_SCROLL)
    names.push_back("scroll_lock");

  std::string out;
  for (const std::string &name : names) {
    if (!out.empty()) {
      out.push_back('|');
    }
    out += name;
  }
  return out;
}

std::string GamepadButtonName(SDL_GamepadButton button) {
  switch (button) {
  case SDL_GAMEPAD_BUTTON_SOUTH:
    return "south";
  case SDL_GAMEPAD_BUTTON_EAST:
    return "east";
  case SDL_GAMEPAD_BUTTON_WEST:
    return "west";
  case SDL_GAMEPAD_BUTTON_NORTH:
    return "north";
  case SDL_GAMEPAD_BUTTON_BACK:
    return "back";
  case SDL_GAMEPAD_BUTTON_GUIDE:
    return "guide";
  case SDL_GAMEPAD_BUTTON_START:
    return "start";
  case SDL_GAMEPAD_BUTTON_LEFT_STICK:
    return "left_stick";
  case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
    return "right_stick";
  case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
    return "left_shoulder";
  case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
    return "right_shoulder";
  case SDL_GAMEPAD_BUTTON_DPAD_UP:
    return "dpad_up";
  case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
    return "dpad_down";
  case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
    return "dpad_left";
  case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
    return "dpad_right";
  case SDL_GAMEPAD_BUTTON_MISC1:
    return "misc1";
  case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
    return "right_paddle1";
  case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
    return "left_paddle1";
  case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
    return "right_paddle2";
  case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
    return "left_paddle2";
  case SDL_GAMEPAD_BUTTON_TOUCHPAD:
    return "touchpad";
  case SDL_GAMEPAD_BUTTON_MISC2:
    return "misc2";
  case SDL_GAMEPAD_BUTTON_MISC3:
    return "misc3";
  case SDL_GAMEPAD_BUTTON_MISC4:
    return "misc4";
  case SDL_GAMEPAD_BUTTON_MISC5:
    return "misc5";
  case SDL_GAMEPAD_BUTTON_MISC6:
    return "misc6";
  default:
    return {};
  }
}

std::string GamepadAxisName(SDL_GamepadAxis axis) {
  switch (axis) {
  case SDL_GAMEPAD_AXIS_LEFTX:
    return "left_x";
  case SDL_GAMEPAD_AXIS_LEFTY:
    return "left_y";
  case SDL_GAMEPAD_AXIS_RIGHTX:
    return "right_x";
  case SDL_GAMEPAD_AXIS_RIGHTY:
    return "right_y";
  case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
    return "left_trigger";
  case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
    return "right_trigger";
  default:
    return {};
  }
}

std::string GamepadTypeName(SDL_GamepadType type) {
  switch (type) {
  case SDL_GAMEPAD_TYPE_STANDARD:
    return "standard";
  case SDL_GAMEPAD_TYPE_XBOX360:
    return "xbox360";
  case SDL_GAMEPAD_TYPE_XBOXONE:
    return "xboxone";
  case SDL_GAMEPAD_TYPE_PS3:
    return "ps3";
  case SDL_GAMEPAD_TYPE_PS4:
    return "ps4";
  case SDL_GAMEPAD_TYPE_PS5:
    return "ps5";
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    return "nintendo_switch_pro";
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    return "nintendo_switch_joycon_left";
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    return "nintendo_switch_joycon_right";
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    return "nintendo_switch_joycon_pair";
  case SDL_GAMEPAD_TYPE_GAMECUBE:
    return "gamecube";
  default:
    return "unknown";
  }
}

std::string SensorName(SDL_SensorType type) {
  switch (type) {
  case SDL_SENSOR_ACCEL:
    return "accelerometer";
  case SDL_SENSOR_GYRO:
    return "gyroscope";
  case SDL_SENSOR_ACCEL_L:
    return "accelerometer_left";
  case SDL_SENSOR_GYRO_L:
    return "gyroscope_left";
  case SDL_SENSOR_ACCEL_R:
    return "accelerometer_right";
  case SDL_SENSOR_GYRO_R:
    return "gyroscope_right";
  default:
    return "unknown";
  }
}

std::string TouchDeviceTypeName(SDL_TouchDeviceType type) {
  switch (type) {
  case SDL_TOUCH_DEVICE_DIRECT:
    return "direct";
  case SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE:
    return "indirect_absolute";
  case SDL_TOUCH_DEVICE_INDIRECT_RELATIVE:
    return "indirect_relative";
  default:
    return "invalid";
  }
}

double NormalizeGamepadAxis(SDL_GamepadAxis axis, Sint16 value) {
  if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
      axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
    return static_cast<double>(std::max<Sint16>(0, value)) / 32767.0;
  }
  if (value < 0) {
    return static_cast<double>(value) / 32768.0;
  }
  return static_cast<double>(value) / 32767.0;
}

} // namespace luna::input
