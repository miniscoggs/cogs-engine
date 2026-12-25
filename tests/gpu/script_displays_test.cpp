// Displays written in TypeScript: the fixture game in tests/fixtures/debug_tools, bundled from its
// debug entry, with a debug host drawing offscreen.

#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/audio/audio.h"
#include "cogs/debug/debug_host.h"
#include "cogs/debug/script_bridge.h"
#include "cogs/game/debug_library.h"
#include "cogs/game/game_runtime.h"

#include <doctest/doctest.h>
#include <imgui.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using cogs::game::GameRuntime;
using cogs::game::GameRuntimeOptions;
using Lines = std::vector<std::string>;

namespace {

const std::string bundle_path = std::string(COGS_TEST_DEBUG_DISPLAYS_DIR) + "/debug_displays.lua";
constexpr std::uint32_t frame_width = 800;
constexpr std::uint32_t frame_height = 800;
constexpr std::uint64_t tick_ns = 1'000'000'000 / 30 + 1; // one of the fixture's 30 a second

struct DisplaysFixture {
    cogs::render::Renderer renderer;
    cogs::assets::Vfs vfs;
    std::unique_ptr<cogs::assets::RendererTextureLoader> loader;
    std::unique_ptr<cogs::assets::Assets> assets;
    cogs::audio::Audio audio;
    cogs::debug::DebugHost host;
    std::vector<cogs::game::RuntimeModuleFactory> modules;
    std::vector<std::function<void()>> before_load;
    std::vector<std::function<void()>> before_frame;
    std::vector<std::function<void()>> after_load;
    std::vector<std::function<void()>> before_close;
    std::string replay_path;
    bool resume = false;
    std::map<std::string, std::string> summary;
    std::unique_ptr<GameRuntime> runtime;

    DisplaysFixture() {
        cogs::test::init_software_renderer(renderer, {0.1, 0.2, 0.3, 1.0}, frame_width,
                                           frame_height);
        loader = std::make_unique<cogs::assets::RendererTextureLoader>(renderer);
        assets = std::make_unique<cogs::assets::Assets>(vfs, *loader);
        REQUIRE(host.init(nullptr, renderer));
        cogs::debug::register_script_bridge({host, runtime, *assets, audio, bundle_path,
                                             before_load, before_frame, [this] { adopt(); },
                                             after_load, before_close, modules, replay_path, resume,
                                             summary});
        runtime = make_runtime();
        adopt();
    }

    std::unique_ptr<GameRuntime> make_runtime() {
        GameRuntimeOptions options;
        options.modules = modules;
        options.pause_on_error = true;
        auto made = std::make_unique<GameRuntime>(*assets, audio, options);
        REQUIRE(made->load_file(bundle_path));
        return made;
    }

    void adopt() {
        for (const auto &step : after_load) {
            step();
        }
    }

    cogs::render::Image draw() {
        return cogs::test::draw_frame(renderer, [this](cogs::render::RenderPass &pass) {
            host.begin_frame(cogs::StepResult{});
            host.end_frame(pass);
        });
    }

    // what a line prints
    Lines run(std::string_view line) {
        host.commands().clear_scrollback();
        host.run_command(line);
        return printed();
    }
    Lines printed() {
        const auto &scrollback = host.commands().scrollback();
        return {scrollback.begin() + (scrollback.empty() ? 0 : 1), scrollback.end()};
    }

    // Defines and shows a display drawn by Lua, and draws it once; the error it raised, if any.
    std::string draw_lua(const std::string &name, const std::string &body) {
        const std::string code = "local n = cogs_native\nn.display_define('" + name + "', '" +
                                 name + "', 300, 300, function() " + body + " end)\nreturn {}";
        REQUIRE(runtime->script().load(code, "chunk.lua").ok());
        host.show_window(name);
        const std::uint64_t errors = runtime->error_count();
        draw();
        CHECK(host.window_visible(name) == (runtime->error_count() == errors));
        return runtime->error_count() == errors ? "" : runtime->last_error()->message;
    }
};

bool contains(const std::string &text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("script displays: the module's natives are the ones its typings declare") {
    DisplaysFixture fixture;
    CHECK(fixture.runtime->undeclared_natives() == Lines{});
    CHECK(fixture.runtime->missing_natives() == Lines{});
}

TEST_CASE("script displays: one with every call draws while shown, and its controls change values") {
    DisplaysFixture fixture;
    const cogs::render::Image without = fixture.draw();
    CHECK_FALSE(fixture.host.window_visible("widgets"));
    CHECK(fixture.run("show widgets") == Lines{"widgets shown"});
    cogs::render::Image with;
    for (int frame = 0; frame < 3; ++frame) {
        with = fixture.draw();
    }
    CHECK(with.pixels != without.pixels);
    const cogs::debug::PanelRect rect = fixture.host.window_rect("widgets");
    CHECK(rect.width == 480.0f);
    CHECK(rect.height == 680.0f);
    CHECK(fixture.run("values") == Lines{"0 false 0.25 3 axle"});

    // where the button and the checkbox are, as in debug_displays.sim but for the window's place
    ImGuiIO &io = ImGui::GetIO();
    const auto press = [&](float x, float y) {
        io.AddMousePosEvent(rect.x + x, rect.y + y);
        fixture.draw();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        fixture.draw();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        fixture.draw();
    };
    press(25.0f, 37.0f);
    press(15.0f, 60.0f);
    CHECK(fixture.run("values") == Lines{"1 true 0.25 3 axle"});
    CHECK(fixture.runtime->error_count() == 0);

    fixture.run("hide widgets");
    CHECK(fixture.draw().pixels == without.pixels);
    cogs::test::check_no_device_errors(fixture.renderer);
}

TEST_CASE("script displays: number, text and choice controls return what the user makes them") {
    DisplaysFixture fixture;
    // each is given the keyboard in turn, by a click with Ctrl held where a click alone would drag
    const std::string body =
        "v = v or { 2, 2.5, 7, 'a', 'left' }"
        " v[1] = n.imgui_slider_number('##1', v[1], 0, 10, true)"
        " v[2] = n.imgui_drag_number('##2', v[2], 1, nil, 5, false)"
        " v[3] = n.imgui_input_number('##3', v[3], 0, true)"
        " v[4] = n.imgui_input_text('##4', v[4])"
        " v[5] = n.imgui_combo('##5', v[5], { 'left', 'right' })";
    REQUIRE(fixture.draw_lua("typing", body) == "");
    const cogs::debug::PanelRect rect = fixture.host.window_rect("typing");
    const float line = ImGui::GetFrameHeightWithSpacing();
    const float first = ImGui::GetFrameHeight() * 1.5f + ImGui::GetStyle().WindowPadding.y;
    ImGuiIO &io = ImGui::GetIO();
    const auto click = [&](float x, float y, bool with_ctrl) {
        io.AddMousePosEvent(rect.x + x, rect.y + y);
        fixture.draw();
        io.AddKeyEvent(ImGuiMod_Ctrl, with_ctrl);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        fixture.draw();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        fixture.draw();
        fixture.draw();
    };
    const auto type_into = [&](int row, const char *text) {
        click(40.0f, first + line * static_cast<float>(row), true);
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_A, true);
        io.AddKeyEvent(ImGuiKey_A, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        for (int frame = 0; frame < 4; ++frame) { // ImGui takes such events a few at a time
            fixture.draw();
        }
        io.AddInputCharactersUTF8(text);
        fixture.draw();
        io.AddKeyEvent(ImGuiKey_Enter, true);
        io.AddKeyEvent(ImGuiKey_Enter, false);
        for (int frame = 0; frame < 3; ++frame) {
            fixture.draw();
        }
    };
    const auto values = [&] {
        fixture.host.commands().clear_scrollback();
        const auto loaded = fixture.runtime->script().load(
            "local t = {} for i, x in ipairs(v) do t[i] = math.type(x) == 'integer' and 'int ' .. x"
            " or tostring(x) end cogs_native.debug_print(table.concat(t, ', ')) return {}",
            "values.lua");
        REQUIRE(loaded.ok());
        return fixture.host.commands().scrollback().back();
    };
    CHECK(values() == "int 2, 2.5, int 7, a, left");
    type_into(0, "4");
    type_into(1, "3.25");
    type_into(2, "12");
    type_into(3, "bolt");
    CHECK(values() == "int 4, 3.25, int 12, bolt, left");
    type_into(0, "99"); // past its limit
    type_into(1, "99");
    CHECK(values() == "int 10, 5.0, int 12, bolt, left");
    click(40.0f, first + line * 4.0f, false);
    click(40.0f, first + line * 6.0f, false); // the second choice, under the list's own padding
    CHECK(values() == "int 10, 5.0, int 12, bolt, right");
    CHECK(fixture.runtime->error_count() == 0);
    cogs::test::check_no_device_errors(fixture.renderer);
}

TEST_CASE("script displays: one that throws is hidden and reported once, and the game runs on") {
    DisplaysFixture fixture;
    fixture.run("show widgets");
    CHECK(fixture.run("show broken") == Lines{"broken shown"});
    for (int frame = 0; frame < 3; ++frame) {
        fixture.draw();
        fixture.runtime->frame(tick_ns);
    }
    CHECK(fixture.printed() ==
          Lines{"broken shown", "broken failed: Error: a display broken on purpose"});
    CHECK_FALSE(fixture.host.window_visible("broken"));
    CHECK(fixture.host.window_visible("widgets"));
    CHECK(fixture.runtime->error_count() == 1);
    CHECK(fixture.runtime->last_error()->label == "display broken");
    CHECK(contains(fixture.runtime->last_error()->traceback, "src/debug/displays.ts"));
    CHECK_FALSE(fixture.runtime->held_by_error());
    CHECK(fixture.runtime->clock().tick_count() == 3);

    fixture.run("show broken"); // shown again, it is tried again
    fixture.draw();
    CHECK(fixture.runtime->error_count() == 2);
    cogs::test::check_no_device_errors(fixture.renderer);
}

TEST_CASE("script displays: an ImGui call from a scene's update is a script error") {
    DisplaysFixture fixture;
    fixture.run("show widgets");
    fixture.draw();
    fixture.run("text_in_update");
    fixture.runtime->frame(tick_ns);
    REQUIRE(fixture.runtime->error_count() == 1);
    CHECK(contains(fixture.runtime->last_error()->message, "only from a display's draw"));
    CHECK(contains(fixture.runtime->last_error()->label, "update"));
}

TEST_CASE("script displays: a mistaken call is a script error that ImGui never sees") {
    DisplaysFixture fixture;
    auto check = [&, count = 0](const std::string &body, std::string_view expected) mutable {
        const std::string message = fixture.draw_lua("lua" + std::to_string(++count), body);
        CAPTURE(message);
        CHECK(contains(message, expected));
    };
    check("n.imgui_pop_id()", "there is no pushId to close");
    check("n.imgui_indent() n.imgui_push_id(1) n.imgui_unindent()", "closed by popId first");
    check("n.imgui_begin_disabled(true)", "beginDisabled not closed by endDisabled");
    check("n.imgui_table_next_row()", "not inside a beginTable");
    check("n.imgui_begin_table('t', 2) n.imgui_begin_child('c', 0, 50) n.imgui_table_next_row()",
          "not inside a beginTable");
    check("n.imgui_begin_table('t', 1) n.imgui_table_headers({ 'a', 'b' })",
          "2 names for 1 columns");
    check("n.imgui_begin_table('t', 1) n.imgui_table_next_row() n.imgui_table_headers({ 'a' })",
          "before the table's rows");
    check("n.imgui_begin_table('t', 512)", "from 1 to 511");
    check("n.imgui_button('')", "must not be empty");
    check("n.imgui_slider_number('s', 1, 0, 1 / 0, false)", "out of range");
    check("n.imgui_slider_number('s', 0 / 0, 0, 1, true)", "out of range");
    check("n.imgui_combo('c', 'a', { 'a', 1 })", "entry 2 of the list is a number");
    check("n.imgui_plot_lines('p', { 1, 'x' }, nil, nil, 0)", "entry 2 of the list is a string");
    // and what looks odd but is not one
    check("n.imgui_plot_lines('p', {}, nil, nil, 0) n.imgui_plot_lines('q', { 0 / 0, 1e300 })", "");
    check("n.imgui_slider_number('s', 0 / 0, 0, 1, false) n.imgui_push_id('') n.imgui_pop_id()", "");
    check("n.imgui_text('%s %n') n.imgui_combo('c', 'z', {})", "");
    CHECK(fixture.runtime->error_count() == 13);

    const auto refusal = [&](const std::string &arguments) {
        const auto loaded = fixture.runtime->script().load(
            "cogs_native.display_define(" + arguments + ", function() end) return {}", "chunk.lua");
        return loaded.error ? loaded.error->message : "";
    };
    CHECK(contains(refusal("'console', '', 1, 1"), "already one of that name"));
    CHECK(contains(refusal("'widgets', '', 1, 1"), "already one of that name"));
    CHECK(contains(refusal("'two words', '', 1, 1"), "not one word"));
    CHECK(contains(refusal("'flat', '', 1, 0"), "must be above 0"));
    CHECK(refusal("'late', '', nil, nil") == "");
    CHECK(fixture.host.show_window("late"));
    cogs::test::check_no_device_errors(fixture.renderer);
}

TEST_CASE("script displays: one that is shown stays shown over a hot reload") {
    DisplaysFixture fixture;
    const std::size_t count = fixture.host.windows().size();
    fixture.run("show widgets");
    fixture.draw();
    std::unique_ptr<GameRuntime> fresh = fixture.make_runtime();
    CHECK(fixture.host.windows().size() == count);
    fixture.runtime = std::move(fresh);
    CHECK_FALSE(fixture.host.show_window("widgets")); // gone with its script
    fixture.adopt();
    CHECK(fixture.host.windows().size() == count);
    CHECK(fixture.host.window_visible("widgets"));
    CHECK_FALSE(fixture.host.window_visible("broken"));
    fixture.draw();
    CHECK(fixture.host.window_rect("widgets").width == 480.0f);
    CHECK(fixture.runtime->error_count() == 0);

    fixture.runtime.reset();
    CHECK_FALSE(fixture.host.show_window("widgets"));
    cogs::test::check_no_device_errors(fixture.renderer);
}
