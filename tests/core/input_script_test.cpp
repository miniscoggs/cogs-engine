#include "cogs/core/input_script.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace {

using cogs::InputScriptLine;

// the SDL events that play every line of `script`, through `actions`
std::vector<SDL_Event> events_for(const cogs::InputScript &script,
                                  const cogs::input::ActionMap &actions, float pixel_density) {
    std::vector<SDL_Event> events;
    for (const InputScriptLine &line : script.lines) {
        std::string error;
        REQUIRE(cogs::append_script_events(line, actions, 7, pixel_density, events, error));
        CHECK(error.empty());
    }
    return events;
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
    for (const char *text :
         {"x confirm", "-1 confirm", "12", "5 confirm now", "5 pointer", "5 pointer 10",
          "5 pointer 10 y", "5 pointer -1 3", "5 pointer 1 2 3", "5 pointer 1.5 2"}) {
        CAPTURE(text);
        const cogs::InputScript script =
            cogs::parse_input_script(std::string("1 confirm\n") + text);
        CHECK(script.lines.empty());
        CHECK(doctest::String(script.error.substr(0, 7).c_str()) == "line 2:");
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
        events_for(cogs::parse_input_script("0 confirm"), actions, 1.0f);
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
    for (const SDL_Event &event :
         events_for(cogs::parse_input_script("0 pointer 640 400"), actions, 2.0f)) {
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
    CHECK_FALSE(cogs::append_script_events(line, actions, 0, 1.0f, events, error));
    CHECK_FALSE(error.empty());
    error.clear();
    line.action = "pointer_drag"; // bound to pointer movement only
    CHECK_FALSE(cogs::append_script_events(line, actions, 0, 1.0f, events, error));
    CHECK_FALSE(error.empty());
    CHECK(events.empty());
}
