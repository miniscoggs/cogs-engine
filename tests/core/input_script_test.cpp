#include "cogs/core/input_script.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

using cogs::InputScriptLine;

// the SDL events that play every line of `script`, through `actions`
std::vector<SDL_Event> events_for(const cogs::InputScript &script,
                                  const cogs::input::ActionMap &actions,
                                  const cogs::ScriptWindow &window) {
    std::vector<SDL_Event> events;
    for (const InputScriptLine &line : script.lines) {
        std::string error;
        REQUIRE(cogs::append_script_events(line, actions, window, events, error));
        CHECK(error.empty());
    }
    return events;
}

// what `script` does to an Input with `actions`, on an 800x600 window
cogs::input::InputFrame play(const std::string &script, const cogs::input::ActionMap &actions) {
    const cogs::InputScript parsed = cogs::parse_input_script(script);
    REQUIRE(doctest::String(parsed.error.c_str()) == "");
    cogs::input::Input input{actions};
    input.set_pointer_space(800.0f, 600.0f, 2.0f);
    for (const SDL_Event &event : events_for(parsed, actions, {7, 800.0f, 600.0f, 2.0f})) {
        input.handle_event(event);
    }
    cogs::input::InputFrame frame;
    input.end_frame(frame);
    return frame;
}

bool has_event(const cogs::input::InputFrame &frame, cogs::input::InputEvent::Kind kind) {
    return std::any_of(frame.events().begin(), frame.events().end(),
                       [kind](const cogs::input::InputEvent &event) { return event.kind == kind; });
}

} // namespace

TEST_CASE("an input script parses actions and pointer clicks, skipping comments and blanks") {
    const cogs::InputScript script = cogs::parse_input_script("# a comment\n"
                                                              "\n"
                                                              "60 confirm   # trailing comment\r\n"
                                                              "  90\tpointer 640 400\n"
                                                              "90 cancel");
    CHECK(doctest::String(script.error.c_str()) == "");
    REQUIRE(script.lines.size() == 3);
    CHECK(script.lines[0].frame == 60);
    CHECK(script.lines[0].kind == InputScriptLine::Kind::Action);
    CHECK(doctest::String(script.lines[0].action.c_str()) == "confirm");
    CHECK(script.lines[1].frame == 90);
    CHECK(script.lines[1].kind == InputScriptLine::Kind::Pointer);
    CHECK(script.lines[1].x == 640);
    CHECK(script.lines[1].y == 400);
    CHECK(doctest::String(script.lines[2].action.c_str()) == "cancel");
}

TEST_CASE("input script lines play in frame order, file order within a frame") {
    const cogs::InputScript script =
        cogs::parse_input_script("30 cancel\n10 quit\n30 confirm\n0 pointer 1 2\n");
    REQUIRE(script.error.empty());
    REQUIRE(script.lines.size() == 4);
    CHECK(script.lines[0].frame == 0);
    CHECK(script.lines[1].frame == 10);
    CHECK(doctest::String(script.lines[2].action.c_str()) == "cancel");
    CHECK(doctest::String(script.lines[3].action.c_str()) == "confirm");
}

TEST_CASE("a malformed input script line is an error naming the line") {
    for (const char *text : {"x confirm",
                             "-1 confirm",
                             "12",
                             "5 confirm now",
                             "5 pointer",
                             "5 pointer 10",
                             "5 pointer 10 y",
                             "5 pointer -1 3",
                             "5 pointer 1 2 3",
                             "5 pointer 1.5 2",
                             "5 pointer sideways 1 2",
                             "5 pointer down 1",
                             "5 touch 1 2",
                             "5 touch down 1",
                             "5 key",
                             "5 key Nonsense",
                             "5 key pad:south",
                             "5 keydown",
                             "5 pad",
                             "5 pad a",
                             "5 paddown south now",
                             "5 axis left_x",
                             "5 axis left_x 1.5",
                             "5 axis left_x far",
                             "5 axis sideways 1",
                             "5 padremove now",
                             "5 command",
                             "5 text",
                             "5 key Shift+",
                             "5 key Alt+A"}) {
        CAPTURE(text);
        const cogs::InputScript script =
            cogs::parse_input_script(std::string("1 confirm\n") + text);
        CHECK(script.lines.empty());
        CHECK(doctest::String(script.error.substr(0, 7).c_str()) == "line 2:");
    }
}

TEST_CASE("a command step keeps its line as typed and plays no events") {
    const cogs::InputScript script =
        cogs::parse_input_script("5 command say  \"two  words\"  # said once\n");
    REQUIRE(script.error.empty());
    REQUIRE(script.lines.size() == 1);
    CHECK(script.lines[0].kind == InputScriptLine::Kind::Command);
    CHECK(script.lines[0].command == "say  \"two  words\"");
    CHECK(events_for(script, cogs::input::default_action_map(), {7}).empty());
}

TEST_CASE("a text step types its characters as they are") {
    const cogs::InputScript script = cogs::parse_input_script("5 text say  \"\xC2\xA3 1\"\n");
    REQUIRE(script.error.empty());
    const std::vector<SDL_Event> events =
        events_for(script, cogs::input::default_action_map(), {7});
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == SDL_EVENT_TEXT_INPUT);
    CHECK(events[0].text.windowID == 7);
    CHECK(std::string(events[0].text.text) == "say  \"\xC2\xA3 1\"");
}

TEST_CASE("a key step's Shift and Ctrl go down before the key and up after it") {
    struct Expected {
        SDL_Scancode scancode;
        bool down;
        int modifiers;
    };
    const int shift = SDL_KMOD_LSHIFT;
    const int both = SDL_KMOD_LSHIFT | SDL_KMOD_LCTRL;
    const std::vector<Expected> expected = {
        {SDL_SCANCODE_LSHIFT, true, shift},  {SDL_SCANCODE_LCTRL, true, both},
        {SDL_SCANCODE_A, true, both},        {SDL_SCANCODE_A, false, both},
        {SDL_SCANCODE_LCTRL, false, shift},  {SDL_SCANCODE_LSHIFT, false, SDL_KMOD_NONE},
    };
    for (const char *text : {"0 key Ctrl+Shift+A", "0 keydown Shift+Ctrl+A\n1 keyup Shift+Ctrl+A"}) {
        CAPTURE(text);
        const std::vector<SDL_Event> events =
            events_for(cogs::parse_input_script(text), cogs::input::default_action_map(), {7});
        REQUIRE(events.size() == expected.size());
        for (std::size_t index = 0; index < events.size(); ++index) {
            CAPTURE(index);
            CHECK(events[index].key.scancode == expected[index].scancode);
            CHECK(events[index].key.down == expected[index].down);
            CHECK(events[index].key.mod == expected[index].modifiers);
        }
    }
}

TEST_CASE("an empty input script has no lines and no error") {
    const cogs::InputScript script = cogs::parse_input_script("");
    CHECK(script.error.empty());
    CHECK(script.lines.empty());
}

TEST_CASE("a scripted action presses and releases its key through Input") {
    const cogs::input::ActionMap actions = cogs::input::default_action_map();
    cogs::input::Input input{actions};
    const std::vector<SDL_Event> events =
        events_for(cogs::parse_input_script("0 confirm"), actions, {7});
    REQUIRE(events.size() == 2);
    CHECK(events[0].type == SDL_EVENT_KEY_DOWN);
    CHECK(events[0].key.windowID == 7);
    CHECK(events[1].type == SDL_EVENT_KEY_UP);
    for (const SDL_Event &event : events) {
        input.handle_event(event);
    }
    cogs::input::InputFrame frame;
    input.end_frame(frame);
    const cogs::input::ActionId confirm = actions.find("confirm");
    CHECK(frame.pressed(confirm));
    CHECK(frame.released(confirm));
    CHECK_FALSE(frame.held(confirm));
}

TEST_CASE("a scripted pointer clicks at its pixel position whatever the pixel density") {
    const cogs::input::ActionMap actions = cogs::input::default_action_map();
    cogs::input::Input input{actions};
    input.set_pointer_space(2560.0f, 1440.0f, 2.0f);
    for (const SDL_Event &event : events_for(cogs::parse_input_script("0 pointer 640 400"), actions,
                                             {7, 2560.0f, 1440.0f, 2.0f})) {
        input.handle_event(event);
    }
    cogs::input::InputFrame frame;
    input.end_frame(frame);
    CHECK(frame.pressed(actions.find("pointer_press")));
    bool went_down = false;
    for (const cogs::input::PointerEvent &event : frame.pointer_events()) {
        if (event.kind == cogs::input::PointerKind::Down) {
            went_down = true;
            CHECK(event.id == cogs::input::mouse_pointer_id);
            CHECK(event.position.x == doctest::Approx(640.0));
            CHECK(event.position.y == doctest::Approx(400.0));
        }
    }
    CHECK(went_down);
}

TEST_CASE("a scripted action must exist and have a key to press") {
    const cogs::input::ActionMap actions = cogs::input::default_action_map();
    std::vector<SDL_Event> events;
    std::string error;
    InputScriptLine line;
    line.action = "jump";
    CHECK_FALSE(cogs::append_script_events(line, actions, {}, events, error));
    CHECK_FALSE(error.empty());
    error.clear();
    line.action = "pointer_drag"; // bound to pointer movement only
    CHECK_FALSE(cogs::append_script_events(line, actions, {}, events, error));
    CHECK_FALSE(error.empty());
    CHECK(events.empty());
}

TEST_CASE("the key commands press, hold and release any key by name") {
    cogs::input::ActionMap actions;
    actions.bind({"run", cogs::input::InputSource::Key, SDL_SCANCODE_LSHIFT});
    const cogs::input::InputFrame tapped = play("0 key Left Shift", actions);
    CHECK(tapped.pressed(0));
    CHECK(tapped.released(0));
    const cogs::input::InputFrame down = play("0 keydown Left Shift", actions);
    CHECK(down.held(0));
    CHECK_FALSE(down.released(0));
    const cogs::input::InputFrame up = play("0 keydown Left Shift\n1 keyup Left Shift", actions);
    CHECK(up.released(0));
    CHECK_FALSE(up.held(0));
}

TEST_CASE("the controller commands need no real device") {
    cogs::input::ActionMap actions;
    actions.bind({"jump", cogs::input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH});
    actions.bind({"left", cogs::input::InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_LEFTX});
    const cogs::input::InputFrame tapped = play("0 pad south", actions);
    CHECK(tapped.pressed(0));
    CHECK(tapped.released(0));
    CHECK(has_event(tapped, cogs::input::InputEvent::Kind::GamepadConnected));
    CHECK(play("0 paddown south", actions).held(0));
    CHECK_FALSE(play("0 paddown south\n1 padup south", actions).held(0));
    CHECK(play("0 axis left_x -1", actions).held(1));
    CHECK_FALSE(play("0 axis left_x -0.3", actions).held(1));
    CHECK_FALSE(play("0 axis left_x -1\n1 axis left_x 0", actions).held(1));

    const cogs::input::InputFrame removed = play("0 paddown south\n1 padremove", actions);
    CHECK(removed.released(0));
    CHECK(has_event(removed, cogs::input::InputEvent::Kind::GamepadDisconnected));
}

TEST_CASE("the pointer and touch commands drag at window pixels") {
    const cogs::input::ActionMap actions = cogs::input::default_action_map();
    const cogs::input::ActionId drag = actions.find("pointer_drag");
    for (const bool is_touch : {false, true}) {
        CAPTURE(is_touch);
        const std::string word = is_touch ? " touch " : " pointer ";
        const std::string held = "0" + word + "down 100 200\n1" + word + "move 300 240\n";
        const cogs::input::InputFrame dragging = play(held, actions);
        CHECK(dragging.held(drag));
        const cogs::input::PointerEvent &moved = dragging.pointer_events().back();
        CHECK(moved.kind == cogs::input::PointerKind::Move);
        CHECK(moved.is_touch == is_touch);
        CHECK(moved.position.x == doctest::Approx(300.0));
        CHECK(moved.position.y == doctest::Approx(240.0));

        const cogs::input::InputFrame up = play(held + "2" + word + "up 300 240", actions);
        CHECK(up.released(drag));
        CHECK(up.pointer_events().back().kind == cogs::input::PointerKind::Up);
    }
}
