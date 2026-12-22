// The ui module in a GameRuntime with no window or GPU: the style table a script gives, what is
// refused, and when the boxes come out.

#include "../view/view_test_support.h"

#include "cogs/audio/audio.h"
#include "cogs/game/game_runtime.h"
#include "cogs/ui/ui_module.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <vector>

using cogs::game::GameRuntime;
using cogs::game::GameRuntimeOptions;
using cogs::test::check_vec;
using cogs::view::HorizontalAnchor;
using cogs::view::LayoutDirection;
using cogs::view::LayoutLength;
using cogs::view::LayoutPoint;
using cogs::view::LayoutStyle;
using cogs::view::NodeHandle;
using cogs::view::Vec2;
using cogs::view::VerticalAnchor;
using cogs::view::ViewRoot;

namespace {

// One node, `node`, for the chunks a test then runs in the same Lua state.
constexpr std::string_view script = R"lua(
native = cogs_native
native.app_configure("ui-module", "", 1280, 720, 0)
node = native.node_create(native.node_root("screen"))
native.app_start(function() end, function() return "" end)
return {}
)lua";

GameRuntimeOptions ui_options() {
    GameRuntimeOptions options;
    options.modules = {&cogs::ui::make_ui_module};
    options.strict_handles = true;
    return options;
}

struct ModuleFixture : cogs::test::ViewFixture {
    cogs::audio::Audio audio;
    GameRuntime runtime;

    explicit ModuleFixture(const GameRuntimeOptions &options = ui_options())
        : runtime(assets, audio, options) {
        REQUIRE(runtime.load(script, "ui_module.lua"));
    }

    // the error a chunk of Lua raises, or an empty string
    std::string failure(std::string_view code) {
        const cogs::script::ScriptResult result =
            runtime.script().load(std::string(code) + "\nreturn {}", "chunk.lua");
        return result.error ? result.error->message : "";
    }
    void run(std::string_view code) { REQUIRE(failure(code) == ""); }
    NodeHandle node() {
        return runtime.tree().children(runtime.tree().root(ViewRoot::Screen)).at(0);
    }
    LayoutStyle style() {
        const LayoutStyle *found = runtime.tree().layout(node());
        REQUIRE(found != nullptr);
        return *found;
    }
};

} // namespace

TEST_CASE("ui module: its natives are the ones its typings declare") {
    ModuleFixture fixture;
    CHECK(fixture.runtime.undeclared_natives() == std::vector<std::string>{});
    CHECK(fixture.runtime.missing_natives() == std::vector<std::string>{});
}

TEST_CASE("ui module: a game without it has no layout natives and is told of none missing") {
    ModuleFixture fixture{GameRuntimeOptions{}};
    CHECK(fixture.runtime.missing_natives() == std::vector<std::string>{});
    fixture.run("assert(native.node_set_layout == nil and native.node_clear_layout == nil)");
}

TEST_CASE("ui module: every field of a style reaches the node") {
    ModuleFixture fixture;
    fixture.run(R"(native.node_set_layout(node, {
        direction = "row", padding = { left = 1, top = 2, right = 3, bottom = 4 }, gap = 5,
        width = 120, height = "62.5%", minWidth = 10, maxWidth = 200, minHeight = 20,
        maxHeight = 300, alignX = "centre", alignY = "bottom", anchor = "topRight",
        pivot = "centre", offset = { x = -8, y = 9.5 }, edgeToEdge = true,
    }))");
    LayoutStyle expected;
    expected.direction = LayoutDirection::Row;
    expected.padding = {1.0f, 2.0f, 3.0f, 4.0f};
    expected.gap = 5.0f;
    expected.width = LayoutLength::fixed(120.0f);
    expected.height = LayoutLength::percent(62.5f);
    expected.min_width = 10.0f;
    expected.max_width = 200.0f;
    expected.min_height = 20.0f;
    expected.max_height = 300.0f;
    expected.align_x = HorizontalAnchor::Centre;
    expected.align_y = VerticalAnchor::Bottom;
    expected.anchor = {HorizontalAnchor::Right, VerticalAnchor::Top};
    expected.pivot = LayoutPoint{HorizontalAnchor::Centre, VerticalAnchor::Middle};
    expected.offset = {-8.0f, 9.5f};
    expected.edge_to_edge = true;
    CHECK(fixture.style() == expected);
}

TEST_CASE("ui module: a style replaces the last one, and what it leaves out takes its default") {
    ModuleFixture fixture;
    fixture.run("native.node_set_layout(node, { gap = 5, width = 'grow', padding = 6 })");
    CHECK(fixture.style().padding.bottom == 6.0f);
    fixture.run("native.node_set_layout(node, { height = 'fit' })");
    CHECK(fixture.style() == LayoutStyle{});
}

TEST_CASE("ui module: a value that makes no sense is an error naming the field") {
    ModuleFixture fixture;
    struct Case {
        const char *style;
        const char *message;
    };
    const Case cases[] = {
        {"{ width = 'wide' }", "width must be a number, 'fit', 'grow' or '0%' to '100%', not wide"},
        {"{ height = '120%' }", "height must be a number"},
        {"{ width = '%' }", "width must be a number"},
        {"{ height = -1 }", "height must be a number of 0 or more"},
        {"{ gap = 0 / 0 }", "gap must be a number of 0 or more"},
        {"{ padding = { left = 'x' } }", "left must be a number of 0 or more"},
        {"{ direction = 'up' }", "direction must be a known option, not up"},
        {"{ anchor = 3 }", "anchor must be a known option"},
        {"{ offset = 4 }", "offset must be a table of x and y"},
        {"{ offset = { x = 1 / 0 } }", "x must be a number"},
        {"nil", "table expected"},
    };
    for (const Case &refused : cases) {
        const std::string message = fixture.failure(
            std::string("native.node_set_layout(node, ") + refused.style + ")");
        CAPTURE(message);
        CHECK(message.find(refused.message) != std::string::npos);
    }
    CHECK(fixture.runtime.tree().layout(fixture.node()) == nullptr);
    fixture.run("native.node_set_layout(node, { maxWidth = 1 / 0 })"); // no maximum
}

TEST_CASE("ui module: a destroyed node is refused") {
    ModuleFixture fixture;
    const std::string message = fixture.failure(
        "native.node_destroy(node) native.node_set_layout(node, {})");
    CHECK(message.find("node_set_layout: argument 1 is a destroyed node") != std::string::npos);
}

TEST_CASE("ui module: nodes are laid out after the script's frame, until the style is cleared") {
    ModuleFixture fixture;
    fixture.run("native.node_set_layout(node, { anchor = 'bottomRight', width = 100, height = 50 })");
    CHECK_FALSE(fixture.runtime.tree().node_size(fixture.node()).has_value());
    fixture.runtime.frame(0);
    check_vec(fixture.runtime.tree().node_size(fixture.node()).value(), {100.0f, 50.0f});
    check_vec(fixture.runtime.tree().local_transform(fixture.node())->position, {1180.0f, 670.0f});
    fixture.run("native.node_clear_layout(node) native.node_set_position(node, 7, 8)");
    fixture.runtime.frame(0);
    check_vec(fixture.runtime.tree().node_size(fixture.node()).value(), {100.0f, 50.0f});
    check_vec(fixture.runtime.tree().local_transform(fixture.node())->position, {7.0f, 8.0f});
}

TEST_CASE("ui module: a script's text wraps unless it says not to") {
    ModuleFixture fixture;
    fixture.font(); // mounts and loads it, so that the script's own load is ready at once
    fixture.run(R"(
        font = native.asset_load_font("fonts/inter", native.asset_scope("global"))
        function say(...)
            native.node_set_text(node, font, 16, "one two three four", "left", "top", ...)
        end
        say()
        native.node_set_layout(node, { width = 60 })
    )");
    fixture.runtime.frame(0);
    const float wrapped = fixture.runtime.tree().node_size(fixture.node())->y;
    fixture.run("say(false)");
    fixture.runtime.frame(0);
    const float single = fixture.runtime.tree().node_size(fixture.node())->y;
    CHECK(single > 0.0f);
    CHECK(wrapped > single * 1.5f);
}
