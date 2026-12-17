#ifndef LUNA_INPUT_SYSTEM_H
#define LUNA_INPUT_SYSTEM_H

#include <span>
#include <unordered_map>
#include <vector>

#include "input/input_event.h"
#include "platform/window.h"

namespace luna {

class InputSystem {
public:
  explicit InputSystem(const WindowState &window) : window_(window) {}
  InputSystem(const InputSystem &) = delete;
  InputSystem &operator=(const InputSystem &) = delete;
  ~InputSystem();

  void HandleEvent(const SDL_Event &event);
  bool HasEvents() const { return !events_.empty(); }
  std::span<const InputEvent> events() const { return events_; }
  void ClearEvents() { events_.clear(); }

  SDL_Window *window() const { return window_.handle; }
  void ConvertWindowPoint(double &x, double &y) const;
  bool SetRelativeMouseMode(bool enabled);
  bool RelativeMouseMode() const { return relative_mouse_mode_; }

  void RefreshGamepads();
  SDL_Gamepad *FindGamepad(SDL_JoystickID id) const;
  const auto &gamepads() const { return gamepads_; }

private:
  void OpenGamepad(SDL_JoystickID id);
  void RemoveGamepad(SDL_JoystickID id);

  const WindowState &window_;
  bool relative_mouse_mode_ = false;
  std::vector<InputEvent> events_;
  std::unordered_map<SDL_JoystickID, SDL_Gamepad *> gamepads_;
};

} // namespace luna

#endif
