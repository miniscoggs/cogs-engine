// GPU-free: what LayoutPass makes of each layout style, read back from the tree.

#include "../view/view_test_support.h"

#include "cogs/core/memory.h"
#include "cogs/ui/layout_pass.h"

#include <SDL3/SDL_log.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

using cogs::test::check_vec;
using cogs::test::metrics_at;
using cogs::view::HorizontalAnchor;
using cogs::view::LayoutDirection;
using cogs::view::LayoutLength;
using cogs::view::LayoutPoint;
using cogs::view::LayoutStyle;
using cogs::view::NodeHandle;
using cogs::view::Rect;
using cogs::view::Vec2;
using cogs::view::VerticalAnchor;
using cogs::view::ViewRoot;

namespace {

constexpr float measure_slack = 0.1f; // dp; measurements round up to a 64th a word

LayoutStyle sized(LayoutLength width, LayoutLength height) {
    LayoutStyle style;
    style.width = width;
    style.height = height;
    return style;
}

LayoutStyle fixed(float width, float height) {
    return sized(LayoutLength::fixed(width), LayoutLength::fixed(height));
}

LayoutStyle container(LayoutDirection direction, float width, float height) {
    LayoutStyle style = fixed(width, height);
    style.direction = direction;
    return style;
}

struct LayoutFixture : cogs::test::ViewFixture {
    cogs::ui::LayoutPass pass;

    LayoutFixture() { tree.set_metrics(metrics_at({800.0f, 600.0f}, 1.0f)); }

    NodeHandle add(NodeHandle parent, const LayoutStyle &style) {
        const NodeHandle node = tree.create(parent);
        REQUIRE(tree.set_layout(node, style));
        return node;
    }

    bool run() { return pass.run(tree, assets); }

    // relative to its parent
    Rect box(NodeHandle node) const {
        const auto size = tree.node_size(node);
        REQUIRE(size.has_value());
        return {tree.local_transform(node)->position, *size};
    }

    void check_box(NodeHandle node, Vec2 position, Vec2 size) const {
        const Rect actual = box(node);
        check_vec(actual.position, position);
        check_vec(actual.size, size);
    }
};

// A text in the project's font, and the rows its glyphs are drawn in.
struct TextFixture : LayoutFixture {
    cogs::view::TextStyle text_style;

    TextFixture() {
        text_style.font = font();
        text_style.size = 20.0f;
    }

    NodeHandle add_text(NodeHandle parent, const LayoutStyle &style, std::string_view text) {
        const NodeHandle node = add(parent, style);
        tree.set_text(node, text_style, text);
        return node;
    }

    const cogs::render::FontMetrics &metrics() const { return assets.get(text_style.font).metrics; }
    float width(std::string_view text) const {
        return cogs::render::measure_text(metrics(), text, text_style.size).x;
    }
    float line_height() const { return metrics().line_height() * text_style.size; }

    struct Row {
        float centre_y;
        float left;
        float right;
        int glyphs;
    };
    // every text here is of capital H, so glyphs on a line share their centre
    std::vector<Row> rows() {
        std::vector<Row> found;
        for (const cogs::render::Sprite &glyph : collect(ViewRoot::Screen)) {
            const float left = glyph.position.x - glyph.size.x * 0.5f;
            const float right = glyph.position.x + glyph.size.x * 0.5f;
            if (found.empty() || std::abs(found.back().centre_y - glyph.position.y) > 1.0f) {
                found.push_back({glyph.position.y, left, right, 0});
            }
            found.back().right = right;
            ++found.back().glyphs;
        }
        return found;
    }
};

class LogCounter {
  public:
    LogCounter() {
        SDL_GetLogOutputFunction(&previous_, &previous_data_);
        SDL_SetLogOutputFunction(output, this);
    }
    ~LogCounter() { SDL_SetLogOutputFunction(previous_, previous_data_); }
    LogCounter(const LogCounter &) = delete;
    LogCounter &operator=(const LogCounter &) = delete;

    int layout_lines = 0;

  private:
    static void SDLCALL output(void *data, int, SDL_LogPriority, const char *message) {
        if (std::string_view(message).find("cogs: ui: layout:") != std::string_view::npos) {
            ++static_cast<LogCounter *>(data)->layout_lines;
        }
    }

    SDL_LogOutputFunction previous_ = nullptr;
    void *previous_data_ = nullptr;
};

} // namespace

TEST_CASE("layout: a row and a column place children by padding and gap") {
    LayoutFixture fixture;
    for (const LayoutDirection direction : {LayoutDirection::Row, LayoutDirection::Column}) {
        const bool row = direction == LayoutDirection::Row;
        LayoutStyle style;
        style.direction = direction;
        style.padding = {1.0f, 2.0f, 3.0f, 4.0f};
        style.gap = 5.0f;
        const NodeHandle parent = fixture.add(fixture.screen(), style);
        const NodeHandle first = fixture.add(parent, fixed(10.0f, 20.0f));
        const NodeHandle second = fixture.add(parent, fixed(30.0f, 40.0f));
        CHECK(fixture.run());
        // it fits its children
        fixture.check_box(parent, {}, row ? Vec2{49.0f, 46.0f} : Vec2{34.0f, 71.0f});
        fixture.check_box(first, {1.0f, 2.0f}, {10.0f, 20.0f});
        fixture.check_box(second, row ? Vec2{16.0f, 2.0f} : Vec2{1.0f, 27.0f}, {30.0f, 40.0f});
    }
}

TEST_CASE("layout: grow shares what fixed and percentage sizes leave") {
    LayoutFixture fixture;
    LayoutStyle style = container(LayoutDirection::Row, 420.0f, 100.0f);
    style.gap = 10.0f;
    const NodeHandle row = fixture.add(fixture.screen(), style);
    const NodeHandle fixed_child = fixture.add(row, fixed(100.0f, 50.0f));
    const LayoutLength grow = LayoutLength::grow();
    const NodeHandle percent_child =
        fixture.add(row, sized(LayoutLength::percent(25.0f), LayoutLength::percent(50.0f)));
    const NodeHandle first_grow = fixture.add(row, sized(grow, grow));
    const NodeHandle second_grow = fixture.add(row, sized(grow, LayoutLength::fixed(10.0f)));
    fixture.run();
    // 420 less three gaps is 390: a quarter is 97.5, which leaves 192.5 for two
    fixture.check_box(fixed_child, {0.0f, 0.0f}, {100.0f, 50.0f});
    fixture.check_box(percent_child, {110.0f, 0.0f}, {97.5f, 50.0f});
    fixture.check_box(first_grow, {217.5f, 0.0f}, {96.25f, 100.0f});
    fixture.check_box(second_grow, {323.75f, 0.0f}, {96.25f, 10.0f});
}

TEST_CASE("layout: minimum and maximum sizes hold") {
    LayoutFixture fixture;
    const NodeHandle row =
        fixture.add(fixture.screen(), container(LayoutDirection::Row, 300.0f, 100.0f));
    LayoutStyle capped = sized(LayoutLength::grow(), LayoutLength::grow());
    capped.max_width = 50.0f;
    capped.max_height = 40.0f;
    const NodeHandle capped_child = fixture.add(row, capped);
    const NodeHandle growing =
        fixture.add(row, sized(LayoutLength::grow(), LayoutLength::fixed(10.0f)));
    LayoutStyle raised; // fits nothing
    raised.min_width = 60.0f;
    raised.min_height = 30.0f;
    const NodeHandle raised_child = fixture.add(row, raised);
    LayoutStyle clamped = fixed(500.0f, 5.0f);
    clamped.max_width = 20.0f;
    clamped.min_height = 15.0f;
    const NodeHandle clamped_child = fixture.add(row, clamped);
    const NodeHandle nothing = fixture.add(row, fixed(0.0f, 0.0f));
    fixture.run();
    fixture.check_box(capped_child, {0.0f, 0.0f}, {50.0f, 40.0f});
    fixture.check_box(growing, {50.0f, 0.0f}, {170.0f, 10.0f});
    fixture.check_box(raised_child, {220.0f, 0.0f}, {60.0f, 30.0f});
    fixture.check_box(clamped_child, {280.0f, 0.0f}, {20.0f, 15.0f});
    CHECK(fixture.box(nothing).size == Vec2{});
}

TEST_CASE("layout: children align on both axes") {
    LayoutFixture fixture;
    constexpr std::array horizontal = {HorizontalAnchor::Left, HorizontalAnchor::Centre,
                                       HorizontalAnchor::Right};
    constexpr std::array vertical = {VerticalAnchor::Top, VerticalAnchor::Middle,
                                     VerticalAnchor::Bottom};
    for (const LayoutDirection direction : {LayoutDirection::Row, LayoutDirection::Column}) {
        for (std::size_t across = 0; across < 3; ++across) {
            for (std::size_t down = 0; down < 3; ++down) {
                LayoutStyle style = container(direction, 100.0f, 80.0f);
                style.align_x = horizontal[across];
                style.align_y = vertical[down];
                const NodeHandle parent = fixture.add(fixture.screen(), style);
                const NodeHandle child = fixture.add(parent, fixed(20.0f, 10.0f));
                fixture.run();
                fixture.check_box(
                    child, {static_cast<float>(across) * 40.0f, static_cast<float>(down) * 35.0f},
                    {20.0f, 10.0f});
            }
        }
    }
}

TEST_CASE("layout: rows and columns nest, each child placed from its own parent") {
    LayoutFixture fixture;
    LayoutStyle column = container(LayoutDirection::Column, 200.0f, 200.0f);
    column.padding = {10.0f, 10.0f, 10.0f, 10.0f};
    column.gap = 10.0f;
    const NodeHandle outer = fixture.add(fixture.screen(), column);
    const NodeHandle header =
        fixture.add(outer, sized(LayoutLength::grow(), LayoutLength::fixed(30.0f)));
    LayoutStyle row = sized(LayoutLength::grow(), LayoutLength::grow());
    row.direction = LayoutDirection::Row;
    row.padding.left = 5.0f;
    const NodeHandle body = fixture.add(outer, row);
    const NodeHandle left =
        fixture.add(body, sized(LayoutLength::fixed(25.0f), LayoutLength::grow()));
    const NodeHandle right = fixture.add(body, sized(LayoutLength::grow(), LayoutLength::grow()));
    const NodeHandle inner = fixture.add(right, fixed(7.0f, 8.0f));
    const NodeHandle after = fixture.add(outer, fixed(1.0f, 1.0f)); // back up two levels
    fixture.run();
    fixture.check_box(header, {10.0f, 10.0f}, {180.0f, 30.0f});
    fixture.check_box(body, {10.0f, 50.0f}, {180.0f, 129.0f});
    fixture.check_box(left, {5.0f, 0.0f}, {25.0f, 129.0f});
    fixture.check_box(right, {30.0f, 0.0f}, {150.0f, 129.0f});
    fixture.check_box(inner, {0.0f, 0.0f}, {7.0f, 8.0f});
    fixture.check_box(after, {10.0f, 189.0f}, {1.0f, 1.0f});
    check_vec(fixture.tree.world_transform(inner)->position, {40.0f, 50.0f});
}

TEST_CASE("layout: a root sits at each anchor of the safe area, or of the window") {
    LayoutFixture fixture;
    const NodeHandle node = fixture.add(fixture.screen(), {});
    const cogs::view::EdgeInsets notch = {40.0f, 20.0f, 0.0f, 60.0f}; // pixels
    for (const cogs::view::EdgeInsets &insets : {cogs::view::EdgeInsets{}, notch}) {
        cogs::view::DisplayMetrics metrics = metrics_at({800.0f, 600.0f}, 2.0f);
        metrics.safe_insets = insets;
        fixture.tree.set_metrics(metrics);
        for (int point = 0; point < 9; ++point) {
            for (const bool edge_to_edge : {false, true}) {
                CAPTURE(point);
                CAPTURE(edge_to_edge);
                const Rect area = edge_to_edge
                                      ? Rect{{}, {400.0f, 300.0f}}
                                      : Rect{{insets.left / 2.0f, insets.top / 2.0f},
                                             {400.0f - insets.left / 2.0f,
                                              300.0f - (insets.top + insets.bottom) / 2.0f}};
                LayoutStyle style = fixed(50.0f, 30.0f);
                style.anchor = {static_cast<HorizontalAnchor>(point % 3),
                                static_cast<VerticalAnchor>(point / 3)};
                style.offset = {3.0f, -4.0f};
                style.edge_to_edge = edge_to_edge;
                const Vec2 share = {static_cast<float>(point % 3) * 0.5f,
                                    static_cast<float>(point / 3) * 0.5f};
                const Vec2 anchor = {area.position.x + share.x * area.size.x + 3.0f,
                                     area.position.y + share.y * area.size.y - 4.0f};
                fixture.tree.set_layout(node, style);
                CHECK(fixture.run());
                fixture.check_box(node, {anchor.x - share.x * 50.0f, anchor.y - share.y * 30.0f},
                                  {50.0f, 30.0f});

                style.pivot = LayoutPoint{HorizontalAnchor::Centre, VerticalAnchor::Bottom};
                fixture.tree.set_layout(node, style);
                CHECK(fixture.run());
                fixture.check_box(node, {anchor.x - 25.0f, anchor.y - 30.0f}, {50.0f, 30.0f});
            }
        }
    }
}

TEST_CASE("layout: a root's grow and percentages are of its area, within its limits") {
    LayoutFixture fixture;
    LayoutStyle style = sized(LayoutLength::grow(), LayoutLength::percent(50.0f));
    const NodeHandle node = fixture.add(fixture.screen(), style);
    cogs::view::DisplayMetrics metrics = metrics_at({800.0f, 600.0f}, 1.0f);
    metrics.safe_insets = {50.0f, 100.0f, 50.0f, 0.0f};
    fixture.tree.set_metrics(metrics);
    fixture.run();
    fixture.check_box(node, {50.0f, 100.0f}, {700.0f, 250.0f});
    style.edge_to_edge = true;
    style.max_height = 200.0f;
    fixture.tree.set_layout(node, style);
    fixture.run();
    fixture.check_box(node, {0.0f, 0.0f}, {800.0f, 200.0f});
}

TEST_CASE("layout: nodes without a style stay put, and a styled one inside is a root") {
    LayoutFixture fixture;
    const NodeHandle parent =
        fixture.add(fixture.screen(), container(LayoutDirection::Row, 300.0f, 100.0f));
    const NodeHandle first = fixture.add(parent, fixed(10.0f, 10.0f));
    const NodeHandle loose = fixture.tree.create(parent);
    fixture.tree.set_position(loose, {77.0f, 66.0f});
    LayoutStyle corner = fixed(20.0f, 20.0f);
    corner.anchor = {HorizontalAnchor::Right, VerticalAnchor::Bottom};
    const NodeHandle inner_root = fixture.add(loose, corner);
    const NodeHandle second = fixture.add(parent, fixed(10.0f, 10.0f));
    fixture.run();
    fixture.check_box(first, {0.0f, 0.0f}, {10.0f, 10.0f});
    fixture.check_box(second, {10.0f, 0.0f}, {10.0f, 10.0f});
    check_vec(fixture.tree.local_transform(loose)->position, {77.0f, 66.0f});
    CHECK_FALSE(fixture.tree.node_size(loose).has_value());
    fixture.check_box(inner_root, {780.0f, 580.0f}, {20.0f, 20.0f});
}

TEST_CASE("layout: it runs again only when something it depends on has changed") {
    TextFixture fixture;
    cogs::view::ViewTree &tree = fixture.tree;
    CHECK_FALSE(fixture.run()); // nothing has a style
    const LayoutStyle style = container(LayoutDirection::Row, 300.0f, 100.0f);
    const NodeHandle parent = fixture.add(fixture.screen(), style);
    const NodeHandle text = fixture.add_text(parent, {}, "H");
    const NodeHandle plain = tree.create(fixture.screen());
    CHECK(fixture.run());
    CHECK_FALSE(fixture.run());

    // none of these can move anything
    tree.set_layout(parent, style);
    tree.set_text(text, fixture.text_style, "H");
    tree.set_tint(text, {1.0, 0.0, 0.0, 1.0});
    tree.set_opacity(parent, 0.5f);
    tree.set_scale(parent, {1.1f, 1.1f});
    tree.set_visible(text, false);
    tree.set_text(plain, fixture.text_style, "HH");
    tree.set_metrics(tree.metrics());
    fixture.collect(ViewRoot::Screen);
    CHECK_FALSE(fixture.run());

    const auto check_reruns = [&](std::string_view change) {
        CAPTURE(change);
        CHECK(fixture.run());
        CHECK_FALSE(fixture.run());
    };
    tree.set_text(text, fixture.text_style, "HH");
    check_reruns("a text");
    fixture.text_style.size = 30.0f;
    tree.set_text(text, fixture.text_style, "HH");
    check_reruns("a font size");
    tree.set_layout(parent, container(LayoutDirection::Column, 300.0f, 100.0f));
    check_reruns("a style");
    const NodeHandle child = fixture.add(parent, {});
    check_reruns("a new node");
    tree.set_parent(text, parent);
    check_reruns("the order of the children");
    tree.destroy(child);
    check_reruns("a node destroyed");
    tree.clear_drawable(text);
    check_reruns("a text removed");
    CHECK(fixture.box(text).size == Vec2{});
    tree.clear_layout(text);
    check_reruns("a style removed");
    tree.set_metrics(metrics_at({640.0f, 480.0f}, 1.0f));
    check_reruns("the window");
}

TEST_CASE("layout: text takes the width it is given and the height of its lines") {
    TextFixture fixture;
    const NodeHandle alone = fixture.add_text(fixture.screen(), {}, "HH HH HH");
    LayoutStyle narrow;
    narrow.max_width = fixture.width("HH HH ") + 1.0f; // two words and a bit
    narrow.padding = {4.0f, 6.0f, 4.0f, 6.0f};
    narrow.max_width += 8.0f;
    fixture.run();
    CHECK(fixture.box(alone).size.x ==
          doctest::Approx(fixture.width("HH HH HH")).epsilon(measure_slack / 50.0f));
    CHECK(fixture.box(alone).size.y == doctest::Approx(fixture.line_height()).epsilon(0.001));
    CHECK(fixture.rows().size() == 1);
    fixture.tree.destroy(alone);

    const NodeHandle wrapped = fixture.add_text(fixture.screen(), narrow, "HH HH HH");
    const NodeHandle loose = fixture.tree.create(fixture.screen()); // no style: never wraps
    fixture.tree.set_text(loose, fixture.text_style, "HH HH HH");
    fixture.tree.set_position(loose, {0.0f, 300.0f});
    fixture.run();
    CHECK(fixture.box(wrapped).size.x <= narrow.max_width);
    CHECK(std::abs(fixture.box(wrapped).size.y - 12.0f - 2.0f * fixture.line_height()) <
          measure_slack);
    const auto rows = fixture.rows();
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].glyphs == 4);
    CHECK(rows[1].glyphs == 2);
    CHECK(rows[2].glyphs == 6);
    CHECK(rows[0].left >= 4.0f);
    CHECK(std::abs(rows[1].left - rows[0].left) < 0.01f);
    CHECK(std::abs(rows[1].centre_y - rows[0].centre_y - fixture.line_height()) <= 1.0f);
}

TEST_CASE("layout: each wrapped line aligns in the node") {
    TextFixture fixture;
    constexpr float box_width = 90.0f;
    LayoutStyle style = sized(LayoutLength::fixed(box_width), LayoutLength::fixed(200.0f));
    const NodeHandle node = fixture.add_text(fixture.screen(), style, "HHHH HH");
    REQUIRE(fixture.width("HHHH HH") > box_width);
    REQUIRE(fixture.width("HHHH ") < box_width);
    for (const HorizontalAnchor align :
         {HorizontalAnchor::Left, HorizontalAnchor::Centre, HorizontalAnchor::Right}) {
        fixture.text_style.horizontal = align;
        fixture.text_style.vertical = VerticalAnchor::Bottom;
        fixture.tree.set_text(node, fixture.text_style, "HHHH HH");
        fixture.run();
        const auto rows = fixture.rows();
        REQUIRE(rows.size() == 2);
        for (const auto &row : rows) {
            // an H has the same margin on both sides
            const float before = row.left;
            const float after = box_width - row.right;
            const float slack = 1.0f; // lines snap to whole pixels
            if (align == HorizontalAnchor::Left) {
                CHECK(before < 3.0f);
                CHECK(after > before);
            } else if (align == HorizontalAnchor::Centre) {
                CHECK(std::abs(before - after) <= 2.0f * slack);
            } else {
                CHECK(after < 3.0f + slack);
                CHECK(before > after);
            }
        }
        CHECK(rows[1].centre_y > 200.0f - fixture.line_height());
    }
}

TEST_CASE("layout: newlines, blank lines and words too wide for the node") {
    TextFixture fixture;
    LayoutStyle style;
    style.width = LayoutLength::fixed(fixture.width("HH ") + 1.0f);
    const NodeHandle node = fixture.add(fixture.screen(), style);
    struct Case {
        std::string_view text;
        std::vector<int> glyphs;
        std::vector<int> lines; // which line each is on
        int line_count;
    };
    for (const Case &expected : std::vector<Case>{
             {"H\nHH", {1, 2}, {0, 1}, 2},
             {"\nH\n\nHH\n", {1, 2}, {1, 3}, 5},
             {"HHHHHH\nH", {6, 1}, {0, 1}, 2},
             {"H HHHHHH H", {1, 6, 1}, {0, 1, 2}, 3},
             {"\n\n", {}, {}, 3},
             {"", {}, {}, 0},
         }) {
        CAPTURE(expected.text);
        fixture.tree.set_text(node, fixture.text_style, expected.text);
        fixture.run();
        CHECK(std::abs(fixture.box(node).size.y - static_cast<float>(expected.line_count) *
                                                      fixture.line_height()) < measure_slack);
        const auto rows = fixture.rows();
        REQUIRE(rows.size() == expected.glyphs.size());
        for (std::size_t row = 0; row < rows.size(); ++row) {
            CHECK(rows[row].glyphs == expected.glyphs[row]);
            CHECK(std::floor(rows[row].centre_y / fixture.line_height()) ==
                  static_cast<float>(expected.lines[row]));
        }
    }
}

TEST_CASE("layout: text that must not wrap stays on one line") {
    TextFixture fixture;
    fixture.text_style.wrap = false;
    LayoutStyle style;
    style.width = LayoutLength::fixed(30.0f);
    fixture.add_text(fixture.screen(), style, "HH HH HH");
    fixture.run();
    const auto rows = fixture.rows();
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].glyphs == 6);
}

TEST_CASE("layout: a fitted padded box never wraps the text it was fitted to") {
    TextFixture fixture;
    LayoutStyle style;
    style.padding = {7.0f, 7.0f, 7.0f, 7.0f};
    const NodeHandle panel = fixture.add(fixture.screen(), style);
    const NodeHandle text = fixture.add(panel, {});
    for (int size = 10; size < 60; ++size) {
        CAPTURE(size);
        fixture.text_style.size = static_cast<float>(size) * 0.83f;
        fixture.tree.set_text(text, fixture.text_style, "H HH H HHH H");
        fixture.run();
        CHECK(fixture.rows().size() == 1);
    }
}

TEST_CASE("layout: a column too full for its texts keeps their lines apart") {
    TextFixture fixture;
    const NodeHandle column = fixture.add(
        fixture.screen(), container(LayoutDirection::Column, fixture.width("HH ") + 1.0f, 30.0f));
    const NodeHandle first = fixture.add_text(column, {}, "HH HH HH");
    const NodeHandle second = fixture.add_text(column, {}, "HH");
    fixture.run();
    CHECK(std::abs(fixture.box(first).size.y - 3.0f * fixture.line_height()) < measure_slack);
    CHECK(fixture.box(second).position.y >= fixture.box(first).size.y);
    CHECK(fixture.box(column).size.y == 30.0f); // they run out of it
}

TEST_CASE("layout: the UI scale changes how much room there is, not how things are measured") {
    TextFixture fixture;
    LayoutStyle style;
    style.width = LayoutLength::fixed(130.0f);
    style.padding = {5.0f, 5.0f, 5.0f, 5.0f};
    const NodeHandle panel = fixture.add(fixture.screen(), style);
    const NodeHandle text = fixture.add_text(panel, {}, "HH HHH H HH HHHH");
    LayoutStyle corner = fixed(10.0f, 10.0f);
    corner.anchor = {HorizontalAnchor::Right, VerticalAnchor::Bottom};
    const NodeHandle cornered = fixture.add(fixture.screen(), corner);
    fixture.run();
    const Rect panel_box = fixture.box(panel);
    const Rect text_box = fixture.box(text);
    const std::size_t line_count = fixture.rows().size();
    CHECK(line_count > 1);
    for (const float ui_scale : {0.75f, 1.1f, 1.5f, 1.0f}) {
        CAPTURE(ui_scale);
        fixture.tree.set_metrics(metrics_at({800.0f, 600.0f}, 1.0f, ui_scale));
        CHECK(fixture.run());
        fixture.check_box(panel, panel_box.position, panel_box.size);
        fixture.check_box(text, text_box.position, text_box.size);
        CHECK(fixture.rows().size() == line_count);
        fixture.check_box(cornered, {800.0f / ui_scale - 10.0f, 600.0f / ui_scale - 10.0f},
                          {10.0f, 10.0f});
    }
}

TEST_CASE("layout: a text is laid out once its font has loaded") {
    LayoutFixture fixture;
    REQUIRE(fixture.vfs.mount(COGS_PROJECT_ASSETS_DIR));
    cogs::view::TextStyle style;
    style.size = 20.0f;
    style.font = fixture.assets.load<cogs::assets::Font>(cogs::AssetId("fonts/inter"),
                                                         cogs::assets::AssetScope::Global);
    const NodeHandle node = fixture.add(fixture.screen(), {});
    fixture.tree.set_text(node, style, "H");
    CHECK(fixture.run());
    CHECK(fixture.box(node).size == Vec2{});
    CHECK_FALSE(fixture.run());
    REQUIRE(fixture.font() == style.font); // waits for it
    CHECK(fixture.run());
    CHECK(fixture.box(node).size.x > 0.0f);
    CHECK_FALSE(fixture.run());
}

TEST_CASE("layout: it outgrows its first arena, and a changing tree does not fill it up") {
    LayoutFixture fixture;
    const auto ui_memory = [] { return cogs::memory::stats()[cogs::MemCategory::ui]; };
    const std::uint64_t before = ui_memory().current_bytes;
    {
        cogs::ui::LayoutPass pass;
        const NodeHandle column = fixture.add(fixture.screen(), {});
        const auto last_child_top = [&](int count) {
            NodeHandle last;
            for (int index = 0; index < count; ++index) {
                last = fixture.add(column, fixed(1.0f, 1.0f));
            }
            REQUIRE(pass.run(fixture.tree, fixture.assets));
            return fixture.box(last).position.y;
        };
        CHECK(last_child_top(10) == 9.0f);
        const std::uint64_t small = ui_memory().current_bytes;
        CHECK(small > before);
        CHECK(small - before < 1024 * 1024);
        CHECK(last_child_top(3000) == 3009.0f);
        for (int round = 0; round < 40; ++round) { // new nodes each time
            for (const NodeHandle child : fixture.tree.children(column)) {
                fixture.tree.destroy(child);
            }
            CHECK(last_child_top(200) == 199.0f);
        }
    }
    CHECK(ui_memory().current_bytes == before);
}

TEST_CASE("layout: a solver error is logged once and the rest is laid out") {
    LayoutFixture fixture;
    const NodeHandle row =
        fixture.add(fixture.screen(), container(LayoutDirection::Row, 100.0f, 100.0f));
    LayoutStyle style = sized(LayoutLength::percent(150.0f), LayoutLength::fixed(10.0f));
    const NodeHandle first = fixture.add(row, style);
    fixture.add(row, style);
    LogCounter log;
    fixture.run();
    style.height = LayoutLength::fixed(20.0f);
    fixture.tree.set_layout(first, style);
    fixture.run();
    CHECK(log.layout_lines == 1);
    fixture.check_box(first, {0.0f, 0.0f}, {150.0f, 20.0f});
}
