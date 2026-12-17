#ifndef LUNA_INPUT_NAMES_H
#define LUNA_INPUT_NAMES_H

#include <SDL3/SDL.h>
#include <string>

namespace luna::input {

std::string StableName(const char *name);
const char *MouseButtonName(Uint8 button);
std::string ModifiersName(SDL_Keymod mod);
std::string GamepadButtonName(SDL_GamepadButton button);
std::string GamepadAxisName(SDL_GamepadAxis axis);
std::string GamepadTypeName(SDL_GamepadType type);
std::string SensorName(SDL_SensorType type);
std::string TouchDeviceTypeName(SDL_TouchDeviceType type);
double NormalizeGamepadAxis(SDL_GamepadAxis axis, Sint16 value);

} // namespace luna::input

#endif
