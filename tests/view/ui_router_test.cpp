// The UI router over a bare tree at one pixel per dp: hit-testing, capture, scopes and focus.

#include "cogs/view/ui_router.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using cogs::input::PointerEvent;
using cogs::input::PointerKind;
using cogs::view::NodeHandle;
using cogs::view::UiDirection;
using cogs::view::UiEvent;
using cogs::view::UiEventType;
using cogs::view::UiRouter;
using cogs::view::Vec2;
using cogs::view::ViewRoot;
using cogs::view::ViewTree;

namespace {

const char *type_name(UiEventType type) {
    constexpr const char *names[] = {"press", "release", "click",   "enter", "leave",
                                     "start", "drag",    "end",     "outside", "focus",
                                     "blur",  "nav",     "confirm", "cancel"};
    return names[static_cast<std::size_t>(type)];
}

struct RouterFixture {
    ViewTree tree;
    UiRouter router{tree};
    std::vector<std::pair<NodeHandle, std::string>> names;

    NodeHandle screen() const { return tree.root(ViewRoot::Screen); }

    NodeHandle sized(std::string name, NodeHandle parent, Vec2 position, Vec2 size) {
        const NodeHandle node = tree.create(parent);
        tree.set_position(node, position);
        tree.set_size(node, size);
        names.emplace_back(node, std::move(name));
        return node;
    }
    NodeHandle button(std::string name, NodeHandle parent, Vec2 position, Vec2 size) {
        const NodeHandle node = sized(std::move(name), parent, position, size);
        tree.set_interactive(node, true);
        tree.set_focusable(node, true);
        return node;
    }

    bool mouse(PointerKind kind, float x, float y) {
        PointerEvent event;
        event.kind = kind;
        event.position = {x, y};
        return router.pointer(event);
    }
    bool touch(PointerKind kind, float x, float y, std::uint32_t id = 1, bool cancelled = false) {
        PointerEvent event;
        event.id = id;
        event.kind = kind;
        event.position = {x, y};
        event.is_touch = true;
        event.cancelled = cancelled;
        return router.pointer(event);
    }

    std::string name_of(NodeHandle node) const {
        for (const auto &[handle, name] : names) {
            if (handle == node) {
                return name;
            }
        }
        return "none";
    }
    std::string focus_name() { return name_of(router.focused()); }

    // the events since the last call, eg "enter a, press a"
    std::string take() {
        std::string text;
        for (const UiEvent &event : router.events()) {
            text += (text.empty() ? "" : ", ") + std::string(type_name(event.type)) + " " +
                    name_of(event.node);
        }
        router.clear_events();
        return text;
    }
};

} // namespace

TEST_CASE("the interactive node drawn last under the pointer is hit") {
    RouterFixture fixture;
    const NodeHandle low = fixture.button("low", fixture.screen(), {0, 0}, {100, 100});
    const NodeHandle high = fixture.button("high", fixture.screen(), {50, 0}, {100, 100});
    fixture.sized("cover", fixture.screen(), {0, 0}, {200, 200}); // draws over both, takes nothing
    CHECK(fixture.tree.hit_test({}, {25, 50}) == low);
    CHECK(fixture.tree.hit_test({}, {75, 50}) == high);
    CHECK(fixture.tree.hit_test({}, {150, 50}).is_null()); // the far edge is outside
    fixture.tree.set_layer(low, 1);
    CHECK(fixture.tree.hit_test({}, {75, 50}) == low);
    fixture.tree.set_visible(low, false);
    CHECK(fixture.tree.hit_test({}, {75, 50}) == high);
    CHECK(fixture.tree.hit_test({}, {25, 50}).is_null());

    // a child draws over its parent
    const NodeHandle child = fixture.button("child", high, {10, 10}, {20, 20});
    CHECK(fixture.tree.hit_test({}, {65, 15}) == child);

    // the screen draws over the world whatever the layers
    const NodeHandle world =
        fixture.button("world", fixture.tree.root(ViewRoot::World), {-640, -360}, {1280, 720});
    fixture.tree.set_layer(world, 9);
    CHECK(fixture.tree.hit_test({}, {75, 50}) == high);
    CHECK(fixture.tree.hit_test({}, {600, 600}) == world);
}

TEST_CASE("a turned and stretched node is hit where it is drawn") {
    RouterFixture fixture;
    const NodeHandle bar = fixture.button("bar", fixture.screen(), {100, 100}, {100, 20});
    fixture.tree.set_rotation(bar, 1.5707963f); // about its centre, 150,110
    CHECK(fixture.tree.hit_test({}, {150, 155}) == bar);
    CHECK(fixture.tree.hit_test({}, {190, 110}).is_null());
    fixture.tree.set_rotation(bar, 0.0f);
    fixture.tree.set_scale(bar, {1.0f, 3.0f});
    CHECK(fixture.tree.hit_test({}, {150, 135}) == bar);
    fixture.tree.set_scale(bar, {0.0f, 1.0f});
    CHECK(fixture.tree.hit_test({}, {150, 110}).is_null());
}

TEST_CASE("a click is a press and release over one node") {
    RouterFixture fixture;
    fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    fixture.button("b", fixture.screen(), {100, 0}, {50, 50});
    CHECK(fixture.mouse(PointerKind::Down, 10, 10));
    CHECK(fixture.mouse(PointerKind::Up, 12, 10));
    CHECK(fixture.take() == "enter a, press a, release a, click a");

    // released elsewhere: a keeps the pointer throughout, and nothing is clicked
    fixture.mouse(PointerKind::Down, 10, 10);
    CHECK(fixture.mouse(PointerKind::Move, 110, 10));
    CHECK(fixture.mouse(PointerKind::Move, 400, 400));
    CHECK(fixture.mouse(PointerKind::Up, 110, 10));
    CHECK(fixture.take() == "press a, leave a, start a, drag a, end a, release a, enter b");
}

TEST_CASE("a pressed pointer drags only past the threshold, and only touches lack hover") {
    RouterFixture fixture;
    fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    fixture.touch(PointerKind::Down, 10, 10);
    fixture.touch(PointerKind::Move, 13, 10);
    CHECK(fixture.take() == "press a");
    fixture.touch(PointerKind::Move, 20, 10);
    fixture.touch(PointerKind::Move, 10, 10); // back again is still the same drag
    fixture.touch(PointerKind::Up, 10, 10);
    CHECK(fixture.take() == "start a, drag a, end a, release a, click a");

    fixture.touch(PointerKind::Down, 10, 10);
    fixture.touch(PointerKind::Up, 10, 10, 1, true); // the system took the finger
    CHECK(fixture.take() == "press a, release a");
}

TEST_CASE("two fingers press two nodes at once") {
    RouterFixture fixture;
    fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    fixture.button("b", fixture.screen(), {100, 0}, {50, 50});
    fixture.touch(PointerKind::Down, 10, 10, 1);
    fixture.touch(PointerKind::Down, 110, 10, 2);
    fixture.touch(PointerKind::Up, 10, 10, 1);
    fixture.touch(PointerKind::Up, 110, 10, 2);
    CHECK(fixture.take() == "press a, press b, release a, click a, release b, click b");
}

TEST_CASE("a pointer pressed on the game stays the game's over the UI") {
    RouterFixture fixture;
    fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    CHECK_FALSE(fixture.mouse(PointerKind::Move, 200, 200));
    CHECK_FALSE(fixture.mouse(PointerKind::Down, 200, 200));
    CHECK_FALSE(fixture.mouse(PointerKind::Move, 10, 10));
    CHECK_FALSE(fixture.mouse(PointerKind::Up, 10, 10));
    CHECK(fixture.take() == "enter a"); // once let go
    CHECK(fixture.mouse(PointerKind::Move, 12, 10));
}

TEST_CASE("the top scope confines pointers and reports presses outside it") {
    RouterFixture fixture;
    const NodeHandle under = fixture.button("under", fixture.screen(), {0, 0}, {50, 50});
    const NodeHandle modal = fixture.sized("modal", fixture.screen(), {100, 100}, {200, 200});
    fixture.button("ok", modal, {10, 10}, {50, 50});
    fixture.tree.set_scope(modal, true);
    CHECK(fixture.router.claims({10, 10}));
    CHECK(fixture.touch(PointerKind::Down, 10, 10));
    CHECK(fixture.touch(PointerKind::Move, 120, 120));
    CHECK(fixture.touch(PointerKind::Up, 120, 120));
    CHECK(fixture.take() == "outside modal");
    CHECK(fixture.touch(PointerKind::Down, 120, 120));
    CHECK(fixture.touch(PointerKind::Up, 120, 120));
    CHECK(fixture.take() == "press ok, release ok, click ok");
    CHECK_FALSE(fixture.router.claims({290, 290})); // inside, on nothing interactive

    // a scope opened later is on top, until it is hidden; one without a size is never left
    const NodeHandle later = fixture.tree.create(fixture.screen());
    fixture.tree.set_scope(later, true);
    CHECK(fixture.tree.top_scope() == later);
    CHECK_FALSE(fixture.router.claims({10, 10}));
    fixture.tree.set_visible(later, false);
    CHECK(fixture.tree.top_scope() == modal);
    fixture.tree.set_scope(modal, false);
    CHECK(fixture.tree.top_scope().is_null());
    CHECK(fixture.tree.hit_test({}, {10, 10}) == under);
}

TEST_CASE("an inert subtree takes neither pointers nor focus, nor is it a scope") {
    RouterFixture fixture;
    const NodeHandle group = fixture.sized("group", fixture.screen(), {0, 0}, {200, 200});
    const NodeHandle inside = fixture.button("a", group, {0, 0}, {50, 50});
    fixture.tree.set_scope(group, true);
    CHECK(fixture.router.set_focus(inside));
    fixture.tree.set_inert(group, true);
    CHECK_FALSE(fixture.router.claims({10, 10}));
    CHECK(fixture.tree.top_scope().is_null());
    CHECK(fixture.router.focused().is_null());
    CHECK_FALSE(fixture.router.set_focus(inside));
    CHECK_FALSE(fixture.router.move_focus(UiDirection::Down));
    CHECK(fixture.take() == "focus a, blur a");
}

TEST_CASE("a click needs its node to be reachable still") {
    RouterFixture fixture;
    const NodeHandle first = fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    fixture.touch(PointerKind::Down, 10, 10);
    fixture.tree.set_inert(first, true);
    CHECK(fixture.touch(PointerKind::Up, 10, 10));
    CHECK(fixture.take() == "press a, release a");

    fixture.tree.set_inert(first, false);
    fixture.touch(PointerKind::Down, 10, 10);
    fixture.take();
    fixture.tree.destroy(first);
    CHECK(fixture.touch(PointerKind::Move, 40, 10)); // the UI's to the end, with no one to tell
    CHECK(fixture.touch(PointerKind::Up, 40, 10));
    CHECK(fixture.take().empty());
}

TEST_CASE("hover follows the tree under a mouse at rest") {
    RouterFixture fixture;
    const NodeHandle first = fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    fixture.mouse(PointerKind::Move, 10, 10);
    fixture.tree.set_visible(first, false);
    fixture.router.refresh();
    fixture.router.refresh();
    CHECK(fixture.take() == "enter a, leave a");
    fixture.tree.set_visible(first, true);
    fixture.router.refresh();
    fixture.touch(PointerKind::Down, 300, 300); // the mouse is no longer in use
    CHECK(fixture.take() == "enter a, leave a");
}

TEST_CASE("focus moves about a grid") {
    RouterFixture fixture;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            fixture.button(std::to_string(row) + std::to_string(column), fixture.screen(),
                           {60.0f * static_cast<float>(column), 60.0f * static_cast<float>(row)},
                           {50, 50});
        }
    }
    CHECK(fixture.router.move_focus(UiDirection::Left)); // nothing focused: the first
    CHECK(fixture.focus_name() == "00");
    const auto move = [&](UiDirection direction) {
        fixture.router.move_focus(direction);
        return fixture.focus_name();
    };
    CHECK(move(UiDirection::Right) == "01");
    CHECK(move(UiDirection::Down) == "11");
    CHECK(move(UiDirection::Down) == "21");
    CHECK_FALSE(fixture.router.move_focus(UiDirection::Down));
    CHECK(move(UiDirection::Left) == "20");
    CHECK_FALSE(fixture.router.move_focus(UiDirection::Left));
    CHECK(move(UiDirection::Up) == "10");
    CHECK(move(UiDirection::Right) == "11");
    CHECK(move(UiDirection::Right) == "12");
    CHECK_FALSE(fixture.router.move_focus(UiDirection::Right));
}

TEST_CASE("focus moves sensibly about ragged layouts") {
    RouterFixture fixture;
    const auto move = [&](NodeHandle from, UiDirection direction) {
        REQUIRE(fixture.router.set_focus(from));
        return fixture.router.move_focus(direction) ? fixture.focus_name() : "none";
    };
    // a wide row between two rows of small buttons, and one short row to the side
    const NodeHandle left = fixture.button("left", fixture.screen(), {0, 0}, {40, 40});
    const NodeHandle right = fixture.button("right", fixture.screen(), {360, 0}, {40, 40});
    const NodeHandle wide = fixture.button("wide", fixture.screen(), {0, 50}, {400, 40});
    const NodeHandle low = fixture.button("low", fixture.screen(), {0, 100}, {40, 40});
    const NodeHandle offset = fixture.button("offset", fixture.screen(), {60, 160}, {100, 40});
    const NodeHandle last = fixture.button("last", fixture.screen(), {0, 260}, {40, 40});
    CHECK(move(left, UiDirection::Down) == "wide");
    CHECK(move(right, UiDirection::Down) == "wide");
    CHECK(move(low, UiDirection::Up) == "wide");
    CHECK(move(left, UiDirection::Right) == "right"); // level, though others are nearer
    CHECK(move(low, UiDirection::Down) == "offset");  // the next row, not the aligned one after it
    CHECK(move(offset, UiDirection::Down) == "last");
    CHECK(move(last, UiDirection::Up) == "offset");
    CHECK(move(wide, UiDirection::Right) == "none");

    // the roots compare in window pixels
    const NodeHandle world = fixture.button("world", fixture.tree.root(ViewRoot::World),
                                            {-640 + 500, -360}, {40, 40});
    CHECK(move(right, UiDirection::Right) == "world");
    CHECK(move(world, UiDirection::Left) == "right");
}

TEST_CASE("focus leaves a node that can no longer hold it") {
    RouterFixture fixture;
    const NodeHandle first = fixture.button("a", fixture.screen(), {0, 0}, {50, 50});
    const NodeHandle second = fixture.button("b", fixture.screen(), {60, 0}, {50, 50});
    fixture.router.set_focus(first);
    fixture.router.set_focus(second);
    CHECK(fixture.take() == "focus a, blur a, focus b");

    fixture.tree.destroy(second); // no blur: there is no node to tell
    fixture.router.refresh();
    CHECK(fixture.take().empty());
    CHECK(fixture.router.focused().is_null());

    fixture.router.set_focus(first);
    fixture.tree.set_visible(first, false);
    fixture.router.refresh();
    CHECK(fixture.take() == "focus a, blur a");

    fixture.tree.set_visible(first, true);
    fixture.router.set_focus(first);
    const NodeHandle modal = fixture.sized("modal", fixture.screen(), {0, 0}, {10, 10});
    fixture.tree.set_scope(modal, true);
    fixture.router.refresh();
    CHECK(fixture.take() == "focus a, blur a");
    CHECK_FALSE(fixture.router.set_focus(first));

    // a node may take focus before layout has sized it, but moves skip it
    const NodeHandle unsized = fixture.button("unsized", modal, {0, 0}, {1, 1});
    fixture.tree.set_size(unsized, std::nullopt);
    CHECK(fixture.router.set_focus(unsized));
    fixture.router.set_focus({});
    CHECK_FALSE(fixture.router.move_focus(UiDirection::Down));
}

TEST_CASE("a held direction repeats after a delay, then steadily") {
    RouterFixture fixture;
    fixture.router.set_focus(fixture.button("a", fixture.screen(), {0, 0}, {50, 50}));
    fixture.take();
    fixture.router.navigate(UiDirection::Down, true);
    CHECK(fixture.take() == "nav a");
    fixture.router.update(5.0f); // the time before the press does not count
    fixture.router.update(0.39f);
    CHECK(fixture.take().empty());
    fixture.router.update(0.02f);
    CHECK(fixture.take() == "nav a");
    fixture.router.update(0.1f);
    CHECK(fixture.take().empty());
    fixture.router.update(0.02f);
    CHECK(fixture.take() == "nav a");
    fixture.router.update(3.0f); // a stall gives one, not a burst
    CHECK(fixture.take() == "nav a");

    // the last direction pressed is the one that repeats
    fixture.router.navigate(UiDirection::Left, true);
    fixture.router.navigate(UiDirection::Down, false);
    fixture.router.update(0.0f);
    fixture.router.update(0.41f);
    REQUIRE(fixture.router.events().size() == 2);
    CHECK(fixture.router.events()[1].direction == UiDirection::Left);
    fixture.take();
    fixture.router.navigate(UiDirection::Left, false);
    fixture.router.update(1.0f);
    CHECK(fixture.take().empty());
}

TEST_CASE("with nothing focused, navigation goes to the top scope, else to no node") {
    RouterFixture fixture;
    fixture.router.confirm();
    CHECK(fixture.take() == "confirm none");
    fixture.tree.set_scope(fixture.sized("modal", fixture.screen(), {0, 0}, {10, 10}), true);
    fixture.router.cancel();
    CHECK(fixture.take() == "cancel modal");
}
