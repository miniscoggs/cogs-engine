#pragma once

#include "cogs/input/input.h"

#include <SDL3/SDL_gamepad.h>

#include <optional>
#include <string>
#include <string_view>

namespace cogs::input {

// The text a binding is stored as, which parse_binding() reads back: a key's scancode name (its
// place on the keyboard, eg "A", "Left Shift", or "scancode:N" for one with no name of its own),
// "mouse:left", "pad:south", "axis:left_x+", "touch" or "drag".
std::string binding_text(const BindingSource &source);
std::optional<BindingSource> parse_binding(std::string_view text);

// What to show a player: the key's name on their layout, or the button as `gamepad` labels it.
// Without a pad the face buttons take Xbox's letters.
std::string binding_label(const BindingSource &source, SDL_Gamepad *gamepad = nullptr);

// The names in "pad:<button>" and "axis:<axis>+", eg "dpad_up", "left_trigger".
std::optional<SDL_GamepadButton> gamepad_button_from_name(std::string_view name);
std::optional<SDL_GamepadAxis> gamepad_axis_from_name(std::string_view name);

} // namespace cogs::input
