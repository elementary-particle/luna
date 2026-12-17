#ifndef LUNA_INPUT_EVENT_H
#define LUNA_INPUT_EVENT_H

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace luna {

struct InputEvent {
  std::string type;
  Uint64 timestamp_ns = 0;
  SDL_WindowID window_id = 0;
  bool has_window_id = false;

  Uint64 keyboard_id = 0;
  Uint64 mouse_id = 0;
  Uint64 touch_id = 0;
  Uint64 finger_id = 0;
  SDL_JoystickID gamepad_id = 0;
  bool has_keyboard_id = false;
  bool has_mouse_id = false;
  bool has_touch_id = false;
  bool has_finger_id = false;
  bool has_gamepad_id = false;

  std::string button;
  std::string axis;
  std::string scancode;
  std::string key;
  std::string sensor;
  std::string wheel_direction;
  std::string touch_device_type;
  std::vector<std::string> candidates;
  std::vector<double> sensor_values;

  std::string text;
  Sint32 start = 0;
  Sint32 length = 0;
  Sint32 selected_candidate = -1;
  bool horizontal = false;

  double x = 0.0;
  double y = 0.0;
  double dx = 0.0;
  double dy = 0.0;
  double raw_x = 0.0;
  double raw_y = 0.0;
  double normalized_x = 0.0;
  double normalized_y = 0.0;
  double pressure = 0.0;
  double wheel_x = 0.0;
  double wheel_y = 0.0;
  int integer_x = 0;
  int integer_y = 0;
  int touchpad = 0;
  int finger = 0;
  Sint16 value = 0;
  double normalized_value = 0.0;

  Uint32 raw = 0;
  Uint32 modifiers = 0;
  Uint32 state = 0;
  Uint8 clicks = 0;
  bool down = false;
  bool repeat = false;
  bool in_bounds = false;
  bool has_position = false;
  bool has_delta = false;
  bool has_normalized_position = false;
  bool has_pressure = false;
};

} // namespace luna

#endif
