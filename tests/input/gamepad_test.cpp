// Controllers, contexts, the device used last and capture, on simulated pads (ids SDL never gave).

#include "cogs/input/input.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

namespace {

using cogs::input::ActionId;
using cogs::input::ActionMap;
using cogs::input::BindingSource;
using cogs::input::CaptureDevice;
using cogs::input::Input;
using cogs::input::InputDevice;
using cogs::input::InputEvent;
using cogs::input::InputFrame;
using cogs::input::InputSource;
using Kind = cogs::input::InputEvent::Kind;

constexpr SDL_JoystickID first_pad = 1001;
constexpr SDL_JoystickID second_pad = 1002;

SDL_Event key(SDL_Scancode scancode, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = scancode;
    event.key.down = down;
    return event;
}

SDL_Event button(SDL_GamepadButton pad_button, bool down, SDL_JoystickID pad = first_pad) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    event.gbutton.which = pad;
    event.gbutton.button = static_cast<Uint8>(pad_button);
    event.gbutton.down = down;
    return event;
}

SDL_Event axis(SDL_GamepadAxis pad_axis, float value, SDL_JoystickID pad = first_pad) {
    SDL_Event event{};
    event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    event.gaxis.which = pad;
    event.gaxis.axis = static_cast<Uint8>(pad_axis);
    event.gaxis.value = static_cast<Sint16>(value * 32767.0f);
    return event;
}

SDL_Event removed(SDL_JoystickID pad) {
    SDL_Event event{};
    event.type = SDL_EVENT_GAMEPAD_REMOVED;
    event.gdevice.which = pad;
    return event;
}

SDL_Event finger_down() {
    SDL_Event event{};
    event.type = SDL_EVENT_FINGER_DOWN;
    event.tfinger.touchID = 7;
    event.tfinger.fingerID = 1;
    return event;
}

SDL_Event mouse_motion(float x) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.which = 1;
    event.motion.x = x;
    return event;
}

InputFrame play(Input &input, std::initializer_list<SDL_Event> events) {
    for (const SDL_Event &event : events) {
        input.handle_event(event);
    }
    InputFrame frame;
    input.end_frame(frame);
    return frame;
}

std::vector<Kind> kinds(const InputFrame &frame) {
    std::vector<Kind> found;
    for (const InputEvent &event : frame.events()) {
        found.push_back(event.kind);
    }
    return found;
}

// null when there is none; points into `frame`
const InputEvent *find_event(const InputFrame &frame, Kind kind) {
    auto found = std::find_if(frame.events().begin(), frame.events().end(),
                              [kind](const InputEvent &event) { return event.kind == kind; });
    return found != frame.events().end() ? &*found : nullptr;
}

constexpr cogs::input::Binding game_bindings[] = {
    {"jump", InputSource::Key, SDL_SCANCODE_SPACE, "game"},
    {"jump", InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH, "game"},
    {"left", InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_LEFTX, "game"},
    {"right", InputSource::GamepadAxisPositive, SDL_GAMEPAD_AXIS_LEFTX, "game"},
    {"menu_confirm", InputSource::Key, SDL_SCANCODE_SPACE, "menu"},
    {"menu_confirm", InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH, "menu"},
};
// ids follow first-mention order
constexpr ActionId jump = 0;
constexpr ActionId left = 1;
constexpr ActionId right = 2;
constexpr ActionId menu_confirm = 3;

void activate(Input &input, std::string_view context) {
    input.set_active_contexts(std::span(&context, 1));
}

Input game_input() {
    Input input{ActionMap(game_bindings)};
    activate(input, "game");
    return input;
}

} // namespace

TEST_CASE("a controller button drives its action") {
    Input input = game_input();
    const InputFrame down = play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true)});
    CHECK(down.pressed(jump));
    CHECK(down.held(jump));
    const InputFrame up = play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, false)});
    CHECK(up.released(jump));
    CHECK_FALSE(up.held(jump));
}

TEST_CASE("an axis presses at one threshold and lets go at a lower one, each way") {
    Input input = game_input();
    CHECK_FALSE(play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.45f)}).held(right));
    CHECK(play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.55f)}).pressed(right));
    const InputFrame wobble =
        play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.45f), axis(SDL_GAMEPAD_AXIS_LEFTX, 0.55f)});
    CHECK(wobble.held(right));
    CHECK(wobble.events().empty());
    CHECK(play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.35f)}).released(right));

    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 1.0f)});
    const InputFrame flicked = play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, -1.0f)});
    CHECK(flicked.released(right));
    CHECK(flicked.pressed(left));
}

TEST_CASE("the pad used last is the active one, and the other's presses let go") {
    Input input = game_input();
    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 1.0f, first_pad)});
    const InputFrame second = play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true, second_pad)});
    CHECK(second.pressed(jump));
    CHECK(second.released(right));
    // a drifting stick does not take over
    CHECK(play(input, {axis(SDL_GAMEPAD_AXIS_LEFTY, 0.2f, first_pad)}).held(jump));
    const InputFrame idle_removed = play(input, {removed(first_pad)});
    CHECK(idle_removed.held(jump));
    CHECK(idle_removed.events().empty());
}

TEST_CASE("unplugging the active pad releases what it held, then says so") {
    Input input = game_input();
    play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true)});
    const InputFrame frame = play(input, {removed(first_pad)});
    CHECK(frame.released(jump));
    CHECK_FALSE(frame.held(jump));
    CHECK((kinds(frame) == std::vector{Kind::ActionReleased, Kind::GamepadDisconnected}));
    // plugged in again
    const InputFrame back = play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true)});
    CHECK((kinds(back) == std::vector{Kind::GamepadConnected, Kind::ActionPressed}));
}

TEST_CASE("actions in an inactive context produce nothing") {
    Input input{ActionMap(game_bindings)};
    const InputFrame none_active =
        play(input, {key(SDL_SCANCODE_SPACE, true), key(SDL_SCANCODE_SPACE, false)});
    CHECK(none_active.events().empty());

    activate(input, "menu");
    const InputFrame menu =
        play(input, {key(SDL_SCANCODE_SPACE, true), key(SDL_SCANCODE_SPACE, false)});
    CHECK(menu.pressed(menu_confirm));
    CHECK_FALSE(menu.pressed(jump));
    CHECK((kinds(menu) == std::vector{Kind::ActionPressed, Kind::ActionReleased}));
}

TEST_CASE("a key held across a context switch waits to be pressed again") {
    Input input = game_input();
    CHECK(play(input, {key(SDL_SCANCODE_SPACE, true)}).pressed(jump));
    activate(input, "menu");
    const InputFrame switched = play(input, {});
    CHECK_FALSE(switched.held(jump));
    CHECK_FALSE(switched.held(menu_confirm));
    CHECK(switched.events().empty());
    CHECK(play(input, {key(SDL_SCANCODE_SPACE, false)}).events().empty());
    CHECK(play(input, {key(SDL_SCANCODE_SPACE, true)}).pressed(menu_confirm));
}

TEST_CASE("contexts can be active together, and one that stays active keeps its holds") {
    Input input = game_input();
    play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true)});
    constexpr std::string_view both[] = {"game", "menu"};
    input.set_active_contexts(both);
    const InputFrame frame = play(input, {});
    CHECK(frame.held(jump));
    CHECK_FALSE(frame.held(menu_confirm));
    CHECK(frame.events().empty());
}

TEST_CASE("replacing the map keeps the contexts and ignores what is still down") {
    Input input = game_input();
    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 1.0f)});
    input.set_action_map(ActionMap(game_bindings));
    const InputFrame still_pushed = play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.9f)});
    CHECK_FALSE(still_pushed.held(right));
    CHECK(still_pushed.events().empty());
    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.0f)});
    CHECK(play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 1.0f)}).pressed(right));
}

TEST_CASE("a change of device is an event, before the press that made it") {
    Input input = game_input();
    CHECK(input.device() == InputDevice::KeyboardMouse);
    const InputFrame keyboard = play(input, {key(SDL_SCANCODE_SPACE, true)});
    CHECK((kinds(keyboard) == std::vector{Kind::ActionPressed})); // no change
    play(input, {key(SDL_SCANCODE_SPACE, false)});

    const InputFrame pad = play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true)});
    CHECK((kinds(pad) ==
           std::vector{Kind::GamepadConnected, Kind::DeviceChanged, Kind::ActionPressed}));
    CHECK(pad.events()[1].device == InputDevice::Controller);

    play(input, {finger_down()});
    CHECK(input.device() == InputDevice::Touch);
    play(input, {mouse_motion(5.0f)});
    CHECK(input.device() == InputDevice::KeyboardMouse);

    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.3f)}); // a drift
    CHECK(input.device() == InputDevice::KeyboardMouse);
    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.8f)});
    CHECK(input.device() == InputDevice::Controller);
    play(input, {mouse_motion(5.0f)}); // a mouse at rest
    CHECK(input.device() == InputDevice::Controller);
}

TEST_CASE("a capture takes the next press of each kind and drives no action with it") {
    struct Press {
        SDL_Event down;
        SDL_Event up;
        BindingSource expected;
        ActionId action;
    };
    const Press presses[] = {
        {key(SDL_SCANCODE_SPACE, true),
         key(SDL_SCANCODE_SPACE, false),
         {InputSource::Key, SDL_SCANCODE_SPACE},
         jump},
        {button(SDL_GAMEPAD_BUTTON_SOUTH, true),
         button(SDL_GAMEPAD_BUTTON_SOUTH, false),
         {InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH},
         jump},
        {axis(SDL_GAMEPAD_AXIS_LEFTX, -1.0f),
         axis(SDL_GAMEPAD_AXIS_LEFTX, 0.0f),
         {InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_LEFTX},
         left},
    };
    for (const Press &press : presses) {
        Input input = game_input();
        input.begin_capture();
        const InputFrame captured = play(input, {press.down});
        const InputEvent *event = find_event(captured, Kind::Captured);
        REQUIRE(event != nullptr);
        CHECK((event->captured == press.expected));
        CHECK_FALSE(captured.held(press.action));
        CHECK_FALSE(captured.pressed(press.action));
        CHECK_FALSE(input.capturing());
        CHECK(play(input, {press.up}).events().empty());
        CHECK(play(input, {press.down}).pressed(press.action)); // back to normal
    }
}

TEST_CASE("a capture for one device leaves the other working") {
    Input input = game_input();
    input.begin_capture(CaptureDevice::Controller);
    CHECK(play(input, {key(SDL_SCANCODE_SPACE, true)}).pressed(jump));
    CHECK(input.capturing());
    play(input, {button(SDL_GAMEPAD_BUTTON_EAST, true)});
    CHECK_FALSE(input.capturing());

    input.begin_capture(CaptureDevice::Keyboard);
    play(input, {button(SDL_GAMEPAD_BUTTON_WEST, true)});
    CHECK(input.capturing());
}

TEST_CASE("a cancelled capture takes nothing, and a stick already pushed is not captured") {
    Input input = game_input();
    input.begin_capture();
    input.cancel_capture();
    CHECK(play(input, {button(SDL_GAMEPAD_BUTTON_SOUTH, true)}).pressed(jump));

    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 1.0f)});
    input.begin_capture();
    play(input, {axis(SDL_GAMEPAD_AXIS_LEFTX, 0.9f), axis(SDL_GAMEPAD_AXIS_LEFTX, 0.0f)});
    CHECK(input.capturing());
}
