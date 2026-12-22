// Input on a pad SDL itself announces and opens: its virtual one, so no hardware is needed.

#include "cogs/input/input.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <utility>

namespace {

using cogs::input::InputEvent;
using cogs::input::InputFrame;
using cogs::input::InputSource;

struct GamepadSubsystem {
    GamepadSubsystem() {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // no window has the focus
        started = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    }
    ~GamepadSubsystem() {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
    }
    GamepadSubsystem(const GamepadSubsystem &) = delete;
    GamepadSubsystem &operator=(const GamepadSubsystem &) = delete;
    bool started = false;
};

// hands `input` the events SDL has for `pad`, passing over any real controller's
InputFrame pump(cogs::input::Input &input, SDL_JoystickID pad) {
    SDL_UpdateGamepads();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        const bool device =
            event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED;
        const bool button = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                            event.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
        if ((device && event.gdevice.which == pad) || (button && event.gbutton.which == pad)) {
            input.handle_event(event);
        }
    }
    InputFrame frame;
    input.end_frame(frame);
    return frame;
}

bool has_event(const InputFrame &frame, InputEvent::Kind kind) {
    return std::any_of(frame.events().begin(), frame.events().end(),
                       [kind](const InputEvent &event) { return event.kind == kind; });
}

} // namespace

TEST_CASE("a pad SDL announces is opened, labelled as its maker does and closed when unplugged") {
    GamepadSubsystem subsystem;
    REQUIRE(subsystem.started);
    SDL_VirtualJoystickDesc description;
    SDL_INIT_INTERFACE(&description);
    description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    description.vendor_id = 0x054c; // Sony's DualSense, whose buttons are not lettered
    description.product_id = 0x0ce6;
    description.naxes = SDL_GAMEPAD_AXIS_COUNT;
    description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&description);
    REQUIRE(id != 0);

    cogs::input::ActionMap map;
    map.bind({"jump", InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH});
    cogs::input::Input input(std::move(map));
    CHECK(has_event(pump(input, id), InputEvent::Kind::GamepadConnected));
    SDL_Gamepad *gamepad = SDL_GetGamepadFromID(id); // null unless Input opened it
    REQUIRE(gamepad != nullptr);
    const std::string label = input.label({InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH});
    CHECK(doctest::String(label.c_str()) == "Cross");

    REQUIRE(SDL_SetJoystickVirtualButton(SDL_GetGamepadJoystick(gamepad), SDL_GAMEPAD_BUTTON_SOUTH,
                                         true));
    CHECK(pump(input, id).pressed(0));

    REQUIRE(SDL_DetachVirtualJoystick(id));
    const InputFrame unplugged = pump(input, id);
    CHECK(unplugged.released(0));
    CHECK(has_event(unplugged, InputEvent::Kind::GamepadDisconnected));
    CHECK(SDL_GetGamepadFromID(id) == nullptr);
}
