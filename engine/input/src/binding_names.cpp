#include "cogs/input/binding_names.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>

#include <array>
#include <charconv>
#include <cstddef>

namespace cogs::input {

namespace {

struct ButtonName {
    std::string_view text;
    const char *label;
};

// by SDL_GamepadButton
constexpr std::array<ButtonName, SDL_GAMEPAD_BUTTON_COUNT> button_names = {{
    {"south", "A"},
    {"east", "B"},
    {"west", "X"},
    {"north", "Y"},
    {"back", "Back"},
    {"guide", "Guide"},
    {"start", "Start"},
    {"left_stick", "Left stick press"},
    {"right_stick", "Right stick press"},
    {"left_shoulder", "Left shoulder"},
    {"right_shoulder", "Right shoulder"},
    {"dpad_up", "D-pad up"},
    {"dpad_down", "D-pad down"},
    {"dpad_left", "D-pad left"},
    {"dpad_right", "D-pad right"},
    {"misc1", "Extra button 1"},
    {"right_paddle1", "Right paddle 1"},
    {"left_paddle1", "Left paddle 1"},
    {"right_paddle2", "Right paddle 2"},
    {"left_paddle2", "Left paddle 2"},
    {"touchpad", "Touchpad press"},
    {"misc2", "Extra button 2"},
    {"misc3", "Extra button 3"},
    {"misc4", "Extra button 4"},
    {"misc5", "Extra button 5"},
    {"misc6", "Extra button 6"},
}};
static_assert(button_names.back().label != nullptr);

struct AxisName {
    std::string_view text;
    const char *positive_label;
    const char *negative_label; // null for a trigger, which goes one way
};

// by SDL_GamepadAxis
constexpr std::array<AxisName, SDL_GAMEPAD_AXIS_COUNT> axis_names = {{
    {"left_x", "Left stick right", "Left stick left"},
    {"left_y", "Left stick down", "Left stick up"},
    {"right_x", "Right stick right", "Right stick left"},
    {"right_y", "Right stick down", "Right stick up"},
    {"left_trigger", "Left trigger", nullptr},
    {"right_trigger", "Right trigger", nullptr},
}};

// by SDL button number, from 1
constexpr std::array<ButtonName, 5> mouse_names = {{
    {"left", "Left mouse button"},
    {"middle", "Middle mouse button"},
    {"right", "Right mouse button"},
    {"x1", "Mouse button 4"},
    {"x2", "Mouse button 5"},
}};
static_assert(SDL_BUTTON_LEFT == 1 && SDL_BUTTON_X2 == mouse_names.size());

constexpr std::string_view scancode_prefix = "scancode:";
constexpr std::string_view mouse_prefix = "mouse:";
constexpr std::string_view pad_prefix = "pad:";
constexpr std::string_view axis_prefix = "axis:";

template <typename Names>
std::optional<std::uint32_t> index_of(const Names &names, std::string_view text) {
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (names[index].text == text) {
            return static_cast<std::uint32_t>(index);
        }
    }
    return std::nullopt;
}

std::string prefixed(std::string_view prefix, std::string_view name) {
    return std::string(prefix).append(name);
}

std::string key_text(std::uint32_t code) {
    const char *name = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
    // some keys have no name, and some share one, eg the two called "Return"
    if (static_cast<std::uint32_t>(SDL_GetScancodeFromName(name)) == code) {
        return name;
    }
    return prefixed(scancode_prefix, std::to_string(code));
}

std::string key_label(std::uint32_t code) {
    const auto scancode = static_cast<SDL_Scancode>(code);
    const std::string on_layout =
        SDL_GetKeyName(SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false));
    if (!on_layout.empty()) {
        return on_layout;
    }
    const std::string by_position = SDL_GetScancodeName(scancode);
    return !by_position.empty() ? by_position : "Key " + std::to_string(code);
}

const char *button_label(std::uint32_t code, SDL_Gamepad *gamepad) {
    const SDL_GamepadButtonLabel label =
        gamepad != nullptr
            ? SDL_GetGamepadButtonLabel(gamepad, static_cast<SDL_GamepadButton>(code))
            : SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN;
    switch (label) {
    case SDL_GAMEPAD_BUTTON_LABEL_A:
        return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X:
        return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return "Cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
        return "Circle";
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
        return "Square";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
        return "Triangle";
    case SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN: // SDL labels the face buttons only
        break;
    }
    return code < button_names.size() ? button_names[code].label : "";
}

std::optional<BindingSource> parse_key(std::string_view text) {
    if (!text.starts_with(scancode_prefix)) {
        const SDL_Scancode scancode = SDL_GetScancodeFromName(std::string(text).c_str());
        if (scancode == SDL_SCANCODE_UNKNOWN) {
            return std::nullopt;
        }
        return BindingSource{InputSource::Key, static_cast<std::uint32_t>(scancode)};
    }
    text.remove_prefix(scancode_prefix.size());
    std::uint32_t code = 0;
    const char *end = text.data() + text.size();
    const auto [parsed_to, error] = std::from_chars(text.data(), end, code);
    if (error != std::errc() || parsed_to != end || code == SDL_SCANCODE_UNKNOWN ||
        code >= SDL_SCANCODE_COUNT) {
        return std::nullopt;
    }
    return BindingSource{InputSource::Key, code};
}

std::optional<BindingSource> parse_axis(std::string_view text) {
    if (!text.ends_with('+') && !text.ends_with('-')) {
        return std::nullopt;
    }
    const bool positive = text.ends_with('+');
    text.remove_suffix(1);
    const std::optional<std::uint32_t> axis = index_of(axis_names, text);
    if (!axis || (!positive && axis_names[*axis].negative_label == nullptr)) {
        return std::nullopt;
    }
    return BindingSource{
        positive ? InputSource::GamepadAxisPositive : InputSource::GamepadAxisNegative, *axis};
}

} // namespace

std::string binding_text(const BindingSource &source) {
    const std::uint32_t code = source.code;
    switch (source.source) {
    case InputSource::Key:
        return key_text(code);
    case InputSource::MouseButton:
        return code >= 1 && code <= mouse_names.size()
                   ? prefixed(mouse_prefix, mouse_names[code - 1].text)
                   : std::string();
    case InputSource::Touch:
        return "touch";
    case InputSource::PointerDrag:
        return "drag";
    case InputSource::GamepadButton:
        return code < button_names.size() ? prefixed(pad_prefix, button_names[code].text)
                                          : std::string();
    case InputSource::GamepadAxisPositive:
        return code < axis_names.size() ? prefixed(axis_prefix, axis_names[code].text) + "+"
                                        : std::string();
    case InputSource::GamepadAxisNegative:
        return code < axis_names.size() ? prefixed(axis_prefix, axis_names[code].text) + "-"
                                        : std::string();
    }
    return {};
}

std::optional<BindingSource> parse_binding(std::string_view text) {
    if (text == "touch") {
        return BindingSource{InputSource::Touch, 0};
    }
    if (text == "drag") {
        return BindingSource{InputSource::PointerDrag, 0};
    }
    if (text.starts_with(mouse_prefix)) {
        const auto index = index_of(mouse_names, text.substr(mouse_prefix.size()));
        return index ? std::optional(BindingSource{InputSource::MouseButton, *index + 1})
                     : std::nullopt;
    }
    if (text.starts_with(pad_prefix)) {
        const auto index = index_of(button_names, text.substr(pad_prefix.size()));
        return index ? std::optional(BindingSource{InputSource::GamepadButton, *index})
                     : std::nullopt;
    }
    if (text.starts_with(axis_prefix)) {
        return parse_axis(text.substr(axis_prefix.size()));
    }
    return parse_key(text);
}

std::string binding_label(const BindingSource &source, SDL_Gamepad *gamepad) {
    const std::uint32_t code = source.code;
    const char *label = nullptr;
    switch (source.source) {
    case InputSource::Key:
        return key_label(code);
    case InputSource::MouseButton:
        label = code >= 1 && code <= mouse_names.size() ? mouse_names[code - 1].label : nullptr;
        break;
    case InputSource::Touch:
        label = "Touch";
        break;
    case InputSource::PointerDrag:
        label = "Drag";
        break;
    case InputSource::GamepadButton:
        label = button_label(code, gamepad);
        break;
    case InputSource::GamepadAxisPositive:
        label = code < axis_names.size() ? axis_names[code].positive_label : nullptr;
        break;
    case InputSource::GamepadAxisNegative:
        label = code < axis_names.size() ? axis_names[code].negative_label : nullptr;
        break;
    }
    return label != nullptr ? label : "";
}

std::optional<SDL_GamepadButton> gamepad_button_from_name(std::string_view name) {
    const auto index = index_of(button_names, name);
    return index ? std::optional(static_cast<SDL_GamepadButton>(*index)) : std::nullopt;
}

std::optional<SDL_GamepadAxis> gamepad_axis_from_name(std::string_view name) {
    const auto index = index_of(axis_names, name);
    return index ? std::optional(static_cast<SDL_GamepadAxis>(*index)) : std::nullopt;
}

} // namespace cogs::input
