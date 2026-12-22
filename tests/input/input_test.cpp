#include "cogs/input/input.h"

#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_touch.h>
#include <doctest/doctest.h>

#include <cstdint>
#include <ostream> // for doctest to print a std::string_view
#include <span>
#include <utility>

namespace {

using cogs::input::ActionId;
using cogs::input::Input;
using cogs::input::InputFrame;
using cogs::input::InputSource;
using cogs::input::PointerEvent;
using cogs::input::PointerKind;

constexpr SDL_MouseID real_mouse = 1;
constexpr SDL_TouchID touch_screen = 7;

SDL_Event key(SDL_Scancode scancode, bool down, bool repeat = false) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = scancode;
    event.key.down = down;
    event.key.repeat = repeat;
    return event;
}

SDL_Event mouse_button(bool down, float x, float y, SDL_MouseID which = real_mouse) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.which = which;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = down;
    event.button.x = x;
    event.button.y = y;
    return event;
}

SDL_Event mouse_motion(float x, float y, SDL_MouseID which = real_mouse) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.which = which;
    event.motion.x = x;
    event.motion.y = y;
    return event;
}

// x and y are normalised to the window, as SDL reports them
SDL_Event finger(SDL_EventType type, SDL_FingerID finger_id, float x, float y,
                 SDL_TouchID touch = touch_screen) {
    SDL_Event event{};
    event.type = type;
    event.tfinger.touchID = touch;
    event.tfinger.fingerID = finger_id;
    event.tfinger.x = x;
    event.tfinger.y = y;
    return event;
}

InputFrame next_frame(Input &input) {
    InputFrame frame;
    input.end_frame(frame);
    return frame;
}

// 800x600 pixels at a pixel density of 2, so the window is 400x300 in SDL's coordinates
Input input_with_space(cogs::input::ActionMap map = cogs::input::default_action_map()) {
    Input input(std::move(map));
    input.set_pointer_space(800.0f, 600.0f, 2.0f);
    return input;
}

} // namespace

TEST_CASE("a held key reports pressed, then held, then released across frames") {
    Input input;
    const ActionId quit = input.action_map().find("quit");
    REQUIRE(quit != cogs::input::no_action);

    input.handle_event(key(SDL_SCANCODE_ESCAPE, true));
    InputFrame pressed = next_frame(input);
    CHECK(pressed.pressed(quit));
    CHECK(pressed.held(quit));
    CHECK_FALSE(pressed.released(quit));

    InputFrame still_held = next_frame(input);
    CHECK_FALSE(still_held.pressed(quit));
    CHECK(still_held.held(quit));
    CHECK_FALSE(still_held.released(quit));

    input.handle_event(key(SDL_SCANCODE_ESCAPE, false));
    InputFrame released = next_frame(input);
    CHECK_FALSE(released.pressed(quit));
    CHECK_FALSE(released.held(quit));
    CHECK(released.released(quit));

    InputFrame idle = next_frame(input);
    CHECK_FALSE(idle.pressed(quit));
    CHECK_FALSE(idle.held(quit));
    CHECK_FALSE(idle.released(quit));
}

TEST_CASE("a press and release between two frames reports both edges") {
    Input input;
    const ActionId confirm = input.action_map().find("confirm");

    input.handle_event(key(SDL_SCANCODE_SPACE, true));
    input.handle_event(key(SDL_SCANCODE_SPACE, false));
    InputFrame tapped = next_frame(input);
    CHECK(tapped.pressed(confirm));
    CHECK(tapped.released(confirm));
    CHECK_FALSE(tapped.held(confirm));

    // up, then down again: both edges, and held at the end
    input.handle_event(key(SDL_SCANCODE_SPACE, true));
    next_frame(input);
    input.handle_event(key(SDL_SCANCODE_SPACE, false));
    input.handle_event(key(SDL_SCANCODE_SPACE, true));
    InputFrame retapped = next_frame(input);
    CHECK(retapped.pressed(confirm));
    CHECK(retapped.released(confirm));
    CHECK(retapped.held(confirm));
}

TEST_CASE("key repeats make no new edges") {
    Input input;
    const ActionId confirm = input.action_map().find("confirm");
    input.handle_event(key(SDL_SCANCODE_RETURN, true));
    next_frame(input);
    input.handle_event(key(SDL_SCANCODE_RETURN, true, true));
    input.handle_event(key(SDL_SCANCODE_RETURN, true, true));
    InputFrame repeated = next_frame(input);
    CHECK_FALSE(repeated.pressed(confirm));
    CHECK(repeated.held(confirm));
}

TEST_CASE("two keys bound to one action hold it until both are released") {
    Input input;
    const ActionId confirm = input.action_map().find("confirm");

    input.handle_event(key(SDL_SCANCODE_SPACE, true));
    CHECK(next_frame(input).pressed(confirm));
    input.handle_event(key(SDL_SCANCODE_RETURN, true));
    InputFrame both = next_frame(input);
    CHECK_FALSE(both.pressed(confirm)); // already held, so no second edge
    CHECK(both.held(confirm));

    input.handle_event(key(SDL_SCANCODE_SPACE, false));
    InputFrame one_left = next_frame(input);
    CHECK(one_left.held(confirm));
    CHECK_FALSE(one_left.released(confirm));

    input.handle_event(key(SDL_SCANCODE_RETURN, false));
    InputFrame none_left = next_frame(input);
    CHECK_FALSE(none_left.held(confirm));
    CHECK(none_left.released(confirm));
}

TEST_CASE("mouse and touch both arrive as pointers with stable ids") {
    Input input = input_with_space();
    const ActionId pointer_press = input.action_map().find("pointer_press");

    input.handle_event(mouse_button(true, 100.0f, 50.0f));
    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 1001, 0.25f, 0.5f));
    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 1002, 0.75f, 0.5f));
    InputFrame down = next_frame(input);
    CHECK(down.pressed(pointer_press));
    std::span<const PointerEvent> down_events = down.pointer_events();
    REQUIRE(down_events.size() == 3);
    CHECK(down_events[0].id == cogs::input::mouse_pointer_id);
    CHECK_FALSE(down_events[0].is_touch);
    CHECK(down_events[0].kind == PointerKind::Down);
    CHECK(down_events[0].position.x == doctest::Approx(200.0f)); // window coordinates x density
    CHECK(down_events[0].position.y == doctest::Approx(100.0f));
    CHECK(down_events[1].is_touch);
    CHECK(down_events[1].position.x == doctest::Approx(200.0f)); // normalised x pixel size
    CHECK(down_events[1].position.y == doctest::Approx(300.0f));
    CHECK(down_events[2].is_touch);
    const std::uint32_t first_finger = down_events[1].id;
    const std::uint32_t second_finger = down_events[2].id;
    CHECK(first_finger != cogs::input::mouse_pointer_id);
    CHECK(second_finger != cogs::input::mouse_pointer_id);
    CHECK(first_finger != second_finger);

    input.handle_event(finger(SDL_EVENT_FINGER_MOTION, 1002, 0.5f, 0.5f));
    input.handle_event(finger(SDL_EVENT_FINGER_UP, 1001, 0.25f, 0.5f));
    InputFrame later = next_frame(input);
    std::span<const PointerEvent> later_events = later.pointer_events();
    REQUIRE(later_events.size() == 2);
    CHECK(later_events[0].id == second_finger);
    CHECK(later_events[0].kind == PointerKind::Move);
    CHECK(later_events[1].id == first_finger);
    CHECK(later_events[1].kind == PointerKind::Up);
    CHECK(later.held(pointer_press)); // the mouse and one finger are still down

    input.handle_event(finger(SDL_EVENT_FINGER_MOTION, 1002, 0.4f, 0.5f));
    InputFrame moved = next_frame(input);
    REQUIRE(moved.pointer_events().size() == 1);
    CHECK(moved.pointer_events()[0].id == second_finger);
}

TEST_CASE("pointers SDL synthesises from the other device are ignored") {
    Input input = input_with_space();
    input.handle_event(mouse_button(true, 10.0f, 10.0f, SDL_TOUCH_MOUSEID));
    input.handle_event(mouse_motion(20.0f, 10.0f, SDL_TOUCH_MOUSEID));
    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 5, 0.1f, 0.1f, SDL_MOUSE_TOUCHID));
    InputFrame frame = next_frame(input);
    CHECK(frame.pointer_events().empty());
    CHECK_FALSE(frame.held(input.action_map().find("pointer_press")));
    CHECK_FALSE(frame.held(input.action_map().find("confirm")));
}

TEST_CASE("a pen tap is one touch pointer, not a mouse as well") {
    Input input = input_with_space();
    const ActionId pointer_press = input.action_map().find("pointer_press");
    // SDL sends a pen as both a mouse and a touch
    input.handle_event(mouse_motion(100.0f, 75.0f, SDL_PEN_MOUSEID));
    input.handle_event(mouse_button(true, 100.0f, 75.0f, SDL_PEN_MOUSEID));
    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 1, 0.25f, 0.25f, SDL_PEN_TOUCHID));
    InputFrame down = next_frame(input);
    REQUIRE(down.pointer_events().size() == 1);
    CHECK(down.pointer_events()[0].is_touch);
    CHECK(down.pointer_events()[0].kind == PointerKind::Down);
    CHECK(down.pressed(pointer_press));

    input.handle_event(mouse_button(false, 100.0f, 75.0f, SDL_PEN_MOUSEID));
    input.handle_event(finger(SDL_EVENT_FINGER_UP, 1, 0.25f, 0.25f, SDL_PEN_TOUCHID));
    InputFrame up = next_frame(input);
    REQUIRE(up.pointer_events().size() == 1);
    CHECK(up.pointer_events()[0].kind == PointerKind::Up);
    CHECK_FALSE(up.held(pointer_press));
}

TEST_CASE("a pointer's consecutive moves merge into its latest position") {
    Input input = input_with_space();
    input.handle_event(mouse_motion(10.0f, 10.0f));
    input.handle_event(mouse_motion(20.0f, 10.0f));
    input.handle_event(mouse_button(true, 20.0f, 10.0f));
    input.handle_event(mouse_motion(30.0f, 10.0f));
    input.handle_event(mouse_motion(40.0f, 15.0f));
    InputFrame frame = next_frame(input);
    std::span<const PointerEvent> events = frame.pointer_events();
    REQUIRE(events.size() == 3);
    CHECK(events[0].kind == PointerKind::Move);
    CHECK(events[0].position.x == doctest::Approx(40.0f));
    CHECK(events[1].kind == PointerKind::Down);
    CHECK(events[2].kind == PointerKind::Move);
    CHECK(events[2].position.x == doctest::Approx(80.0f));
    CHECK(events[2].position.y == doctest::Approx(30.0f));
}

TEST_CASE("pointer_drag holds once a pressed pointer moves past the threshold") {
    Input input = input_with_space();
    const ActionId pointer_drag = input.action_map().find("pointer_drag");

    input.handle_event(mouse_motion(50.0f, 50.0f)); // moving with no button is not a drag
    input.handle_event(mouse_motion(90.0f, 50.0f));
    CHECK_FALSE(next_frame(input).held(pointer_drag));

    input.handle_event(mouse_button(true, 90.0f, 50.0f));
    input.handle_event(mouse_motion(91.0f, 50.0f)); // 2 pixels: under the threshold
    CHECK_FALSE(next_frame(input).held(pointer_drag));
    input.handle_event(mouse_motion(95.0f, 50.0f));
    InputFrame dragging = next_frame(input);
    CHECK(dragging.pressed(pointer_drag));
    input.handle_event(mouse_button(false, 95.0f, 50.0f));
    CHECK(next_frame(input).released(pointer_drag));

    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 3, 0.5f, 0.5f));
    input.handle_event(finger(SDL_EVENT_FINGER_MOTION, 3, 0.6f, 0.5f));
    CHECK(next_frame(input).pressed(pointer_drag));
    input.handle_event(finger(SDL_EVENT_FINGER_CANCELED, 3, 0.6f, 0.5f));
    CHECK(next_frame(input).released(pointer_drag));
}

TEST_CASE("the default map has the engine's actions, and a tap confirms") {
    Input input = input_with_space();
    const cogs::input::ActionMap &map = input.action_map();
    for (const char *name : {"confirm", "cancel", "pointer_press", "pointer_drag", "quit"}) {
        CHECK_MESSAGE(map.find(name) != cogs::input::no_action, name);
    }
    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 9, 0.5f, 0.5f));
    input.handle_event(finger(SDL_EVENT_FINGER_UP, 9, 0.5f, 0.5f));
    InputFrame tapped = next_frame(input);
    CHECK(tapped.pressed(map.find("confirm")));
    CHECK(tapped.released(map.find("confirm")));
    CHECK_FALSE(tapped.pressed(map.find("cancel")));
}

TEST_CASE("an app's own bindings extend the map") {
    cogs::input::ActionMap map = cogs::input::default_action_map();
    const ActionId confirm = map.find("confirm");
    map.bind({"pause", InputSource::Key, SDL_SCANCODE_P});
    map.bind({"confirm", InputSource::MouseButton, SDL_BUTTON_RIGHT});
    CHECK(map.find("confirm") == confirm); // binding a known name adds no action
    const ActionId pause = map.find("pause");
    REQUIRE(pause != cogs::input::no_action);
    CHECK(map.name(pause) == "pause");

    Input input = input_with_space(std::move(map));
    input.handle_event(key(SDL_SCANCODE_P, true));
    SDL_Event right_click = mouse_button(true, 1.0f, 1.0f);
    right_click.button.button = SDL_BUTTON_RIGHT;
    input.handle_event(right_click);
    InputFrame frame = next_frame(input);
    CHECK(frame.pressed(pause));
    CHECK(frame.pressed(confirm));
    CHECK(frame.pointer_events().empty()); // only the left button is a pointer
}

TEST_CASE("losing focus releases held keys") {
    Input input;
    const ActionId quit = input.action_map().find("quit");
    input.handle_event(key(SDL_SCANCODE_ESCAPE, true));
    next_frame(input);
    SDL_Event focus_lost{};
    focus_lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    input.handle_event(focus_lost);
    InputFrame frame = next_frame(input);
    CHECK_FALSE(frame.held(quit));
    CHECK(frame.released(quit));
}

TEST_CASE("clearing a frame's edges keeps what is held") {
    Input input = input_with_space();
    const ActionId quit = input.action_map().find("quit");
    input.handle_event(key(SDL_SCANCODE_ESCAPE, true));
    input.handle_event(mouse_motion(1.0f, 1.0f));
    InputFrame frame = next_frame(input);
    frame.clear_edges();
    CHECK_FALSE(frame.pressed(quit));
    CHECK(frame.held(quit));
    CHECK(frame.pointer_events().empty());
    CHECK_FALSE(frame.held(cogs::input::no_action));
    CHECK_FALSE(InputFrame().pressed(quit)); // a frame from before any input
}

TEST_CASE("a claimed press drives no action until it is let go, but its pointer events arrive") {
    constexpr cogs::input::Binding table[] = {
        {"press", InputSource::MouseButton, SDL_BUTTON_LEFT},
        {"press", InputSource::Touch, 0},
        {"press", InputSource::Key, SDL_SCANCODE_SPACE},
        {"drag", InputSource::PointerDrag, 0},
    };
    Input input = input_with_space(cogs::input::ActionMap(table));
    const ActionId press = input.action_map().find("press");
    const ActionId drag = input.action_map().find("drag");
    input.set_pointer_claim( // the left half of the window
        [](cogs::input::PointerPosition position) { return position.x < 400.0f; });

    input.handle_event(mouse_button(true, 100.0f, 50.0f));
    input.handle_event(mouse_motion(300.0f, 50.0f)); // off it, still claimed
    InputFrame claimed = next_frame(input);
    CHECK(claimed.pointer_events().size() == 2);
    CHECK_FALSE(claimed.held(press));
    CHECK_FALSE(claimed.held(drag));
    input.handle_event(key(SDL_SCANCODE_SPACE, true)); // another source works meanwhile
    CHECK(next_frame(input).pressed(press));
    input.handle_event(key(SDL_SCANCODE_SPACE, false));
    input.handle_event(mouse_button(false, 300.0f, 50.0f));
    next_frame(input);

    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 1, 0.25f, 0.5f));
    CHECK_FALSE(next_frame(input).held(press));
    input.handle_event(finger(SDL_EVENT_FINGER_DOWN, 2, 0.75f, 0.5f));
    CHECK(next_frame(input).pressed(press)); // the second finger is not claimed
    input.handle_event(finger(SDL_EVENT_FINGER_CANCELED, 2, 0.75f, 0.5f));
    InputFrame cancelled = next_frame(input);
    CHECK(cancelled.released(press));
    REQUIRE(cancelled.pointer_events().size() == 1);
    CHECK(cancelled.pointer_events()[0].cancelled);
}

TEST_CASE("the frame says whether a pointer was used last") {
    Input input = input_with_space();
    CHECK(next_frame(input).pointer_used_last());
    input.handle_event(key(SDL_SCANCODE_A, true));
    CHECK_FALSE(next_frame(input).pointer_used_last());
    CHECK_FALSE(next_frame(input).pointer_used_last()); // it stays so
    input.handle_event(mouse_motion(5.0f, 5.0f));
    CHECK(next_frame(input).pointer_used_last());
}
