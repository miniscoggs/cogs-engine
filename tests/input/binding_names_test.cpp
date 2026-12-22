#include "cogs/input/binding_names.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>

namespace {

using cogs::input::binding_label;
using cogs::input::binding_text;
using cogs::input::BindingSource;
using cogs::input::InputSource;
using cogs::input::parse_binding;

void check_round_trip(const BindingSource &source) {
    const std::string text = binding_text(source);
    CAPTURE(text);
    CHECK_FALSE(text.empty());
    const std::optional<BindingSource> parsed = parse_binding(text);
    REQUIRE(parsed.has_value());
    CHECK((*parsed == source));
    CHECK_FALSE(binding_label(source).empty());
}

bool text_is(const BindingSource &source, const char *text) { return binding_text(source) == text; }
bool label_is(const BindingSource &source, const char *label) {
    return binding_label(source) == label;
}

} // namespace

TEST_CASE("every binding's text reads back as the same binding") {
    for (std::uint32_t code = SDL_SCANCODE_UNKNOWN + 1; code < SDL_SCANCODE_COUNT; ++code) {
        check_round_trip({InputSource::Key, code}); // unnamed keys and shared names included
    }
    for (std::uint32_t code = 0; code < SDL_GAMEPAD_BUTTON_COUNT; ++code) {
        check_round_trip({InputSource::GamepadButton, code});
    }
    for (std::uint32_t code = 0; code < SDL_GAMEPAD_AXIS_COUNT; ++code) {
        check_round_trip({InputSource::GamepadAxisPositive, code});
    }
    for (std::uint32_t code = 0; code < SDL_GAMEPAD_AXIS_LEFT_TRIGGER; ++code) {
        check_round_trip({InputSource::GamepadAxisNegative, code});
    }
    for (std::uint32_t code = SDL_BUTTON_LEFT; code <= SDL_BUTTON_X2; ++code) {
        check_round_trip({InputSource::MouseButton, code});
    }
    check_round_trip({InputSource::Touch, 0});
    check_round_trip({InputSource::PointerDrag, 0});
}

TEST_CASE("binding text is the stored format") {
    CHECK(text_is({InputSource::Key, SDL_SCANCODE_A}, "A"));
    CHECK(text_is({InputSource::Key, SDL_SCANCODE_LSHIFT}, "Left Shift"));
    CHECK(text_is({InputSource::MouseButton, SDL_BUTTON_LEFT}, "mouse:left"));
    CHECK(text_is({InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH}, "pad:south"));
    CHECK(text_is({InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_DPAD_UP}, "pad:dpad_up"));
    CHECK(text_is({InputSource::GamepadAxisPositive, SDL_GAMEPAD_AXIS_LEFTX}, "axis:left_x+"));
    CHECK(text_is({InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_RIGHTY}, "axis:right_y-"));
}

TEST_CASE("text that names no binding is refused") {
    for (const char *text :
         {"", "Nonsense", "mouse:", "mouse:up", "pad:a", "pad:south ", "axis:left_x", "axis:+",
          "axis:left_trigger-", "scancode:0", "scancode:99999", "scancode:4x", "scancode:"}) {
        CAPTURE(text);
        CHECK_FALSE(parse_binding(text).has_value());
    }
}

TEST_CASE("labels are what a player reads, with Xbox's letters when no pad is open") {
    CHECK(label_is({InputSource::Key, SDL_SCANCODE_SPACE}, "Space"));
    CHECK(label_is({InputSource::Key, SDL_SCANCODE_LEFT}, "Left"));
    CHECK(label_is({InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH}, "A"));
    CHECK(label_is({InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_START}, "Start"));
    CHECK(label_is({InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_LEFTY}, "Left stick up"));
    CHECK(label_is({InputSource::GamepadAxisPositive, SDL_GAMEPAD_AXIS_LEFT_TRIGGER},
                   "Left trigger"));
    // the key's name on the player's layout, whatever that is
    const std::string on_layout =
        SDL_GetKeyName(SDL_GetKeyFromScancode(SDL_SCANCODE_Q, SDL_KMOD_NONE, false));
    REQUIRE_FALSE(on_layout.empty());
    CHECK(label_is({InputSource::Key, SDL_SCANCODE_Q}, on_layout.c_str()));
}
