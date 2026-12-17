#include "input/input_system.h"

#include <utility>

#include "input/input_names.h"

namespace luna {

void InputSystem::RefreshGamepads() {
  int count = 0;
  SDL_JoystickID *ids = SDL_GetGamepads(&count);
  if (!ids) {
    return;
  }

  for (int i = 0; i < count; ++i) {
    OpenGamepad(ids[i]);
  }
  SDL_free(ids);
}

InputSystem::~InputSystem() {
  for (auto &[id, state] : gamepads_) {
    (void)id;
    if (state) {
      SDL_CloseGamepad(state);
    }
  }
}

void InputSystem::OpenGamepad(SDL_JoystickID id) {
  if (id == 0 || gamepads_.contains(id) || !SDL_IsGamepad(id)) {
    return;
  }

  SDL_Gamepad *gamepad = SDL_OpenGamepad(id);
  if (gamepad) {
    gamepads_.emplace(id, gamepad);
  }
}

void InputSystem::RemoveGamepad(SDL_JoystickID id) {
  auto it = gamepads_.find(id);
  if (it == gamepads_.end()) {
    return;
  }
  if (it->second) {
    SDL_CloseGamepad(it->second);
  }
  gamepads_.erase(it);
}

SDL_Gamepad *InputSystem::FindGamepad(SDL_JoystickID id) const {
  auto it = gamepads_.find(id);
  return it == gamepads_.end() ? nullptr : it->second;
}

bool InputSystem::SetRelativeMouseMode(bool enabled) {
  if (!window_.handle ||
      !SDL_SetWindowRelativeMouseMode(window_.handle, enabled))
    return false;
  relative_mouse_mode_ = enabled;
  return true;
}

void InputSystem::ConvertWindowPoint(double &x, double &y) const {
  x *= window_.pixel_density;
  y *= window_.pixel_density;
}

void InputSystem::HandleEvent(const SDL_Event &event) {
  InputEvent out;
  out.timestamp_ns = event.common.timestamp;

  switch (event.type) {
  case SDL_EVENT_QUIT:
    out.type = "quit";
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP:
    out.type = event.type == SDL_EVENT_KEY_DOWN ? "key_down" : "key_up";
    out.has_window_id = event.key.windowID != 0;
    out.window_id = event.key.windowID;
    out.has_keyboard_id = true;
    out.keyboard_id = event.key.which;
    out.scancode = input::StableName(SDL_GetScancodeName(event.key.scancode));
    out.key = input::StableName(SDL_GetKeyName(event.key.key));
    out.raw = event.key.raw;
    out.modifiers = event.key.mod;
    out.down = event.key.down;
    out.repeat = event.key.repeat;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_TEXT_INPUT:
    out.type = "text_input";
    out.has_window_id = event.text.windowID != 0;
    out.window_id = event.text.windowID;
    out.text = event.text.text ? event.text.text : "";
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_TEXT_EDITING:
    out.type = "text_editing";
    out.has_window_id = event.edit.windowID != 0;
    out.window_id = event.edit.windowID;
    out.text = event.edit.text ? event.edit.text : "";
    out.start = event.edit.start;
    out.length = event.edit.length;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_TEXT_EDITING_CANDIDATES:
    out.type = "text_editing_candidates";
    out.has_window_id = event.edit_candidates.windowID != 0;
    out.window_id = event.edit_candidates.windowID;
    out.selected_candidate = event.edit_candidates.selected_candidate;
    out.horizontal = event.edit_candidates.horizontal;
    for (Sint32 i = 0; i < event.edit_candidates.num_candidates; ++i) {
      const char *candidate = event.edit_candidates.candidates[i];
      out.candidates.emplace_back(candidate ? candidate : "");
    }
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_KEYMAP_CHANGED:
    out.type = "keymap_changed";
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_KEYBOARD_ADDED:
  case SDL_EVENT_KEYBOARD_REMOVED:
    out.type = event.type == SDL_EVENT_KEYBOARD_ADDED ? "keyboard_added"
                                                      : "keyboard_removed";
    out.has_keyboard_id = true;
    out.keyboard_id = event.kdevice.which;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_MOUSE_ADDED:
  case SDL_EVENT_MOUSE_REMOVED:
    if (event.mdevice.which == SDL_TOUCH_MOUSEID)
      return;
    out.type =
        event.type == SDL_EVENT_MOUSE_ADDED ? "mouse_added" : "mouse_removed";
    out.has_mouse_id = true;
    out.mouse_id = event.mdevice.which;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_WINDOW_EXPOSED:
  case SDL_EVENT_WINDOW_RESTORED:
    out.type = "window_redraw";
    out.has_window_id = event.window.windowID != 0;
    out.window_id = event.window.windowID;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_DID_ENTER_FOREGROUND:
    out.type = "window_redraw";
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_WINDOW_RESIZED:
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
  case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    // Wake input-waiting scripts so they can rebuild density-dependent caches.
    out.type = "window_changed";
    out.has_window_id = event.window.windowID != 0;
    out.window_id = event.window.windowID;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_WINDOW_MOUSE_ENTER:
  case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    out.type = event.type == SDL_EVENT_WINDOW_MOUSE_ENTER ? "mouse_enter"
                                                          : "mouse_leave";
    out.has_window_id = event.window.windowID != 0;
    out.window_id = event.window.windowID;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_MOUSE_MOTION: {
    if (event.motion.which == SDL_TOUCH_MOUSEID)
      return;
    out.type = "mouse_motion";
    out.has_window_id = event.motion.windowID != 0;
    out.window_id = event.motion.windowID;
    out.has_mouse_id = true;
    out.mouse_id = event.motion.which;
    out.state = event.motion.state;
    out.raw_x = event.motion.x;
    out.raw_y = event.motion.y;
    out.x = event.motion.x;
    out.y = event.motion.y;
    out.dx = event.motion.xrel;
    out.dy = event.motion.yrel;
    ConvertWindowPoint(out.x, out.y);
    ConvertWindowPoint(out.dx, out.dy);
    out.has_position = true;
    out.has_delta = true;
    out.in_bounds = out.x >= 0.0 && out.y >= 0.0 &&
        out.x <= static_cast<double>(window_.pixel_width) &&
        out.y <= static_cast<double>(window_.pixel_height);
    events_.push_back(std::move(out));
    break;
  }
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP: {
    if (event.button.which == SDL_TOUCH_MOUSEID)
      return;
    out.type = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? "mouse_button_down"
                                                         : "mouse_button_up";
    out.has_window_id = event.button.windowID != 0;
    out.window_id = event.button.windowID;
    out.has_mouse_id = true;
    out.mouse_id = event.button.which;
    out.button = input::MouseButtonName(event.button.button);
    out.down = event.button.down;
    out.clicks = event.button.clicks;
    out.raw_x = event.button.x;
    out.raw_y = event.button.y;
    out.x = event.button.x;
    out.y = event.button.y;
    ConvertWindowPoint(out.x, out.y);
    out.has_position = true;
    out.in_bounds = out.x >= 0.0 && out.y >= 0.0 &&
        out.x <= static_cast<double>(window_.pixel_width) &&
        out.y <= static_cast<double>(window_.pixel_height);
    events_.push_back(std::move(out));
    break;
  }
  case SDL_EVENT_MOUSE_WHEEL:
    if (event.wheel.which == SDL_TOUCH_MOUSEID)
      return;
    out.type = "mouse_wheel";
    out.has_window_id = event.wheel.windowID != 0;
    out.window_id = event.wheel.windowID;
    out.has_mouse_id = true;
    out.mouse_id = event.wheel.which;
    out.wheel_x = event.wheel.x;
    out.wheel_y = event.wheel.y;
    out.integer_x = event.wheel.integer_x;
    out.integer_y = event.wheel.integer_y;
    out.wheel_direction =
        event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? "flipped" : "normal";
    out.raw_x = event.wheel.mouse_x;
    out.raw_y = event.wheel.mouse_y;
    out.x = event.wheel.mouse_x;
    out.y = event.wheel.mouse_y;
    ConvertWindowPoint(out.x, out.y);
    out.has_position = true;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_FINGER_DOWN:
  case SDL_EVENT_FINGER_UP:
  case SDL_EVENT_FINGER_MOTION:
  case SDL_EVENT_FINGER_CANCELED: {
    if (event.tfinger.touchID == SDL_MOUSE_TOUCHID)
      return;
    if (event.type == SDL_EVENT_FINGER_DOWN) {
      out.type = "finger_down";
    } else if (event.type == SDL_EVENT_FINGER_UP) {
      out.type = "finger_up";
    } else if (event.type == SDL_EVENT_FINGER_MOTION) {
      out.type = "finger_motion";
    } else {
      out.type = "finger_canceled";
    }
    out.has_window_id = event.tfinger.windowID != 0;
    out.window_id = event.tfinger.windowID;
    out.has_touch_id = true;
    out.touch_id = event.tfinger.touchID;
    out.has_finger_id = true;
    out.finger_id = event.tfinger.fingerID;
    out.normalized_x = event.tfinger.x;
    out.normalized_y = event.tfinger.y;
    out.dx = event.tfinger.dx;
    out.dy = event.tfinger.dy;
    out.pressure = event.tfinger.pressure;
    out.has_normalized_position = true;
    out.has_delta = true;
    out.has_pressure = true;
    // Touch position and motion use the same physical pixel space as drawing.
    out.has_position = window_.pixel_width > 0 && window_.pixel_height > 0;
    out.dx *= window_.pixel_width;
    out.dy *= window_.pixel_height;
    if (out.has_position) {
      const double pixel_x = out.normalized_x * window_.pixel_width;
      const double pixel_y = out.normalized_y * window_.pixel_height;
      out.x = pixel_x;
      out.y = pixel_y;
      out.raw_x = pixel_x / window_.pixel_density;
      out.raw_y = pixel_y / window_.pixel_density;
      out.in_bounds = out.x >= 0.0 && out.y >= 0.0 &&
          out.x <= window_.pixel_width && out.y <= window_.pixel_height;
    }
    events_.push_back(std::move(out));
    break;
  }
  case SDL_EVENT_GAMEPAD_ADDED:
    OpenGamepad(event.gdevice.which);
    out.type = "gamepad_added";
    out.has_gamepad_id = true;
    out.gamepad_id = event.gdevice.which;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_GAMEPAD_REMOVED:
    out.type = "gamepad_removed";
    out.has_gamepad_id = true;
    out.gamepad_id = event.gdevice.which;
    events_.push_back(std::move(out));
    RemoveGamepad(event.gdevice.which);
    break;
  case SDL_EVENT_GAMEPAD_REMAPPED:
    out.type = "gamepad_remapped";
    out.has_gamepad_id = true;
    out.gamepad_id = event.gdevice.which;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
    const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
    out.type = "gamepad_axis";
    out.has_gamepad_id = true;
    out.gamepad_id = event.gaxis.which;
    out.axis = input::GamepadAxisName(axis);
    out.value = event.gaxis.value;
    out.normalized_value = input::NormalizeGamepadAxis(axis, event.gaxis.value);
    events_.push_back(std::move(out));
    break;
  }
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
    out.type = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
        ? "gamepad_button_down"
        : "gamepad_button_up";
    out.has_gamepad_id = true;
    out.gamepad_id = event.gbutton.which;
    out.button = input::GamepadButtonName(
        static_cast<SDL_GamepadButton>(event.gbutton.button));
    out.down = event.gbutton.down;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
  case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
  case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
    if (event.type == SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN) {
      out.type = "gamepad_touchpad_down";
    } else if (event.type == SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION) {
      out.type = "gamepad_touchpad_motion";
    } else {
      out.type = "gamepad_touchpad_up";
    }
    out.has_gamepad_id = true;
    out.gamepad_id = event.gtouchpad.which;
    out.touchpad = event.gtouchpad.touchpad;
    out.finger = event.gtouchpad.finger;
    out.normalized_x = event.gtouchpad.x;
    out.normalized_y = event.gtouchpad.y;
    out.pressure = event.gtouchpad.pressure;
    out.has_normalized_position = true;
    out.has_pressure = true;
    events_.push_back(std::move(out));
    break;
  case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
    out.type = "gamepad_sensor";
    out.has_gamepad_id = true;
    out.gamepad_id = event.gsensor.which;
    out.sensor =
        input::SensorName(static_cast<SDL_SensorType>(event.gsensor.sensor));
    out.sensor_values = {
        event.gsensor.data[0], event.gsensor.data[1], event.gsensor.data[2]};
    events_.push_back(std::move(out));
    break;
  default:
    break;
  }
}

} // namespace luna
