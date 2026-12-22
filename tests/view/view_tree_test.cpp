// GPU-free: the view tree's transforms, draw order, destruction, stale handles and reparenting,
// read back through collect().

#include "cogs/view/view_tree.h"

#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace cogs::literals;
using cogs::render::Sprite;
using cogs::render::SpriteVector;
using cogs::view::BoxDrawable;
using cogs::view::DisplayMetrics;
using cogs::view::NodeHandle;
using cogs::view::SpriteDrawable;
using cogs::view::Transform;
using cogs::view::Vec2;
using cogs::view::ViewRoot;
using cogs::view::ViewTree;

namespace {

constexpr float quarter_turn = 1.5707963f;

// Decodes for real and uploads nowhere.
class CpuTextureLoader final : public cogs::assets::TextureLoader {
  public:
    bool decode(std::span<const std::uint8_t> file, cogs::assets::DecodedImage &image,
                std::string &error) const override {
        return cogs::assets::decode_png(file, image, error);
    }
    bool upload(const cogs::assets::DecodedImage &, cogs::assets::Texture &,
                std::string &) override {
        return true;
    }
};

struct ViewFixture {
    cogs::assets::Vfs vfs{{0}};
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    ViewTree tree;

    NodeHandle world() const { return tree.root(ViewRoot::World); }
    NodeHandle screen() const { return tree.root(ViewRoot::Screen); }

    NodeHandle sized_box(NodeHandle parent, Vec2 position, Vec2 size, const BoxDrawable &box = {}) {
        const NodeHandle node = tree.create(parent);
        tree.set_position(node, position);
        tree.set_size(node, size);
        tree.set_box(node, box);
        return node;
    }

    // the project's font, loaded before it returns
    cogs::assets::AssetHandle<cogs::assets::Font> font() {
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        const auto handle =
            assets.load<cogs::assets::Font>("fonts/inter"_asset, cogs::assets::AssetScope::Global);
        const std::uint64_t deadline = SDL_GetTicks() + 10000;
        while (assets.state(handle) != cogs::assets::AssetState::Ready &&
               SDL_GetTicks() < deadline) {
            assets.pump();
        }
        REQUIRE(assets.state(handle) == cogs::assets::AssetState::Ready);
        return handle;
    }

    // a node whose untextured sprite is tagged by its tint's red channel
    NodeHandle tagged(NodeHandle parent, int tag, std::int32_t layer = 0) {
        const NodeHandle node = tree.create(parent);
        SpriteDrawable sprite;
        sprite.size = {1.0f, 1.0f};
        sprite.tint = {tag / 100.0, 0.0, 0.0, 1.0};
        tree.set_sprite(node, sprite);
        tree.set_layer(node, layer);
        return node;
    }

    SpriteVector collect(ViewRoot which = ViewRoot::World) {
        SpriteVector sprites{cogs::StdAllocator<Sprite>(cogs::MemCategory::scenes)};
        tree.collect(which, assets, sprites);
        return sprites;
    }

    std::vector<int> tags(ViewRoot which = ViewRoot::World) {
        std::vector<int> result;
        for (const Sprite &sprite : collect(which)) {
            result.push_back(static_cast<int>(sprite.color.r * 100.0 + 0.5));
        }
        return result;
    }
};

// Records stale-handle reports for the life of one test instead of logging them.
class ReportCapture {
  public:
    ReportCapture() { previous_ = cogs::set_stale_handle_reporter(record); }
    ~ReportCapture() { cogs::set_stale_handle_reporter(previous_); }
    ReportCapture(const ReportCapture &) = delete;
    ReportCapture &operator=(const ReportCapture &) = delete;

    [[maybe_unused]] static inline int count = 0; // read only when COGS_SLOT_MAP_DEBUG

  private:
    static void record(const cogs::StaleHandleReport &) { ++count; }

    cogs::StaleHandleReporter previous_;
};

DisplayMetrics metrics_at(Vec2 pixel_size, float display_scale, float ui_scale = 1.0f) {
    DisplayMetrics metrics;
    metrics.pixel_size = pixel_size;
    metrics.display_scale = display_scale;
    metrics.ui_scale = ui_scale;
    return metrics;
}

void check_vec(Vec2 actual, Vec2 expected) {
    CHECK(actual.x == doctest::Approx(expected.x).epsilon(1e-4));
    CHECK(actual.y == doctest::Approx(expected.y).epsilon(1e-4));
}

} // namespace

TEST_CASE("transforms compose down the tree and opacity multiplies") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    const NodeHandle parent = tree.create(fixture.world());
    tree.set_transform(parent, {{100.0f, 0.0f}, quarter_turn, {2.0f, 2.0f}});
    tree.set_opacity(parent, 0.5f);
    const NodeHandle child = tree.create(parent);
    tree.set_transform(child, {{10.0f, 0.0f}, quarter_turn, {1.0f, 3.0f}});
    tree.set_opacity(child, 0.5f);

    const Transform world = *tree.world_transform(child);
    check_vec(world.position, {100.0f, 20.0f}); // scaled by 2, turned clockwise to point down
    CHECK(world.rotation == doctest::Approx(2.0f * quarter_turn));
    check_vec(world.scale, {2.0f, 6.0f});
    CHECK(*tree.world_opacity(child) == doctest::Approx(0.25f));

    SUBCASE("a change reaches the subtree, and only from the changed node down") {
        tree.set_position(parent, {0.0f, 0.0f});
        check_vec(tree.world_transform(child)->position, {0.0f, 20.0f});
        tree.set_position(child, {0.0f, 5.0f});
        check_vec(tree.world_transform(child)->position, {-10.0f, 0.0f});
        check_vec(tree.world_transform(parent)->position, {0.0f, 0.0f});
    }
}

TEST_CASE("a sprite rotates about its pivot, and its centre follows") {
    ViewFixture fixture;
    const NodeHandle node = fixture.tree.create(fixture.world());
    SpriteDrawable sprite;
    sprite.size = {20.0f, 10.0f};
    sprite.pivot = {0.0f, 0.0f}; // the top left at the node's origin
    fixture.tree.set_sprite(node, sprite);
    fixture.tree.set_transform(node, {{50.0f, 50.0f}, quarter_turn, {2.0f, 2.0f}});
    const SpriteVector sprites = fixture.collect();
    REQUIRE(sprites.size() == 1);
    // the centre is 20, 10 from the pivot at scale 2, turned clockwise: -10, 20
    check_vec(sprites[0].position, {40.0f, 70.0f});
    check_vec(sprites[0].size, {40.0f, 20.0f});
    CHECK(sprites[0].rotation == doctest::Approx(quarter_turn));
    CHECK(sprites[0].texture == nullptr); // no texture asset: the tint alone
}

TEST_CASE("layers order a root across branches, tree order breaks ties, hidden subtrees skip") {
    ViewFixture fixture;
    const NodeHandle left = fixture.tagged(fixture.world(), 1, 0);
    const NodeHandle right = fixture.tagged(fixture.world(), 2, 0);
    fixture.tagged(left, 3, 5);
    fixture.tagged(left, 4, 0);
    fixture.tagged(right, 5, -1);
    const NodeHandle hidden = fixture.tagged(right, 6, 0);
    fixture.tagged(hidden, 7, 9);
    fixture.tree.set_visible(hidden, false);
    CHECK(fixture.tags() == std::vector<int>{5, 1, 4, 2, 3});

    const SpriteVector sprites = fixture.collect();
    for (std::size_t index = 0; index < sprites.size(); ++index) {
        CHECK(sprites[index].layer == static_cast<std::int32_t>(index)); // renumbered in order
    }

    fixture.tree.set_visible(hidden, true);
    CHECK(fixture.tags() == std::vector<int>{5, 1, 4, 2, 6, 3, 7});
    CHECK(fixture.tags(ViewRoot::Screen).empty());
}

TEST_CASE("destroying a node destroys its subtree and leaves its handles stale") {
    ReportCapture capture;
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    const NodeHandle keep = fixture.tagged(fixture.world(), 1);
    const NodeHandle doomed = fixture.tagged(fixture.world(), 2);
    const NodeHandle child = fixture.tagged(doomed, 3);
    const NodeHandle grandchild = fixture.tagged(child, 4);
    fixture.tagged(keep, 5);
    CHECK(tree.size() == 7);

    CHECK(tree.destroy(doomed));
    CHECK(tree.size() == 4);
    CHECK_FALSE(tree.contains(doomed));
    CHECK_FALSE(tree.contains(child));
    CHECK_FALSE(tree.contains(grandchild));
    CHECK(tree.children(fixture.world()) == std::vector<NodeHandle>{keep});
    CHECK(fixture.tags() == std::vector<int>{1, 5});

    ReportCapture::count = 0;
    CHECK_FALSE(tree.set_position(child, {1.0f, 1.0f}));
    CHECK_FALSE(tree.destroy(grandchild));
    CHECK(tree.create(doomed).is_null());
    CHECK_FALSE(tree.world_transform(child).has_value());
#if COGS_SLOT_MAP_DEBUG
    CHECK(ReportCapture::count == 4);
#endif

    CHECK_FALSE(tree.destroy(fixture.world()));
    CHECK(tree.contains(fixture.world()));
}

TEST_CASE("reparenting moves a subtree, but never under itself") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    const NodeHandle first = fixture.tagged(fixture.world(), 1);
    const NodeHandle second = fixture.tagged(fixture.world(), 2);
    const NodeHandle child = fixture.tagged(first, 3);
    const NodeHandle grandchild = fixture.tagged(child, 4);
    tree.set_position(second, {100.0f, 0.0f});
    tree.set_position(grandchild, {1.0f, 0.0f});

    CHECK_FALSE(tree.set_parent(first, grandchild));
    CHECK_FALSE(tree.set_parent(first, first));
    CHECK_FALSE(tree.set_parent(fixture.world(), second));
    CHECK(fixture.tags() == std::vector<int>{1, 3, 4, 2});

    REQUIRE(tree.set_parent(child, second));
    CHECK(tree.parent(child) == second);
    CHECK(tree.children(first).empty());
    CHECK(fixture.tags() == std::vector<int>{1, 2, 3, 4});
    check_vec(tree.world_transform(grandchild)->position, {101.0f, 0.0f});

    REQUIRE(tree.set_parent(second, tree.root(ViewRoot::Screen))); // across roots
    CHECK(fixture.tags() == std::vector<int>{1});
    CHECK(fixture.tags(ViewRoot::Screen) == std::vector<int>{2, 3, 4});
}

TEST_CASE("a 10,000-deep chain updates, draws and destroys without recursion") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    constexpr int depth = 10000;
    NodeHandle top;
    NodeHandle node = fixture.world();
    for (int index = 0; index < depth; ++index) {
        node = fixture.tagged(node, 1);
        tree.set_position(node, {1.0f, 0.0f});
        if (top.is_null()) {
            top = node;
        }
    }
    check_vec(tree.world_transform(node)->position, {static_cast<float>(depth), 0.0f});
    CHECK(fixture.collect().size() == depth);
    CHECK(tree.destroy(top));
    CHECK(tree.size() == 2);
}

TEST_CASE("a texture that is not ready draws the placeholder, and text waits for its font") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    const auto texture = fixture.assets.load<cogs::assets::Texture>(
        "missing/texture"_asset, cogs::assets::AssetScope::Global);
    const auto font = fixture.assets.load<cogs::assets::Font>("missing/font"_asset,
                                                              cogs::assets::AssetScope::Global);
    fixture.assets.pump();
    const NodeHandle sprite_node = tree.create(fixture.world());
    SpriteDrawable sprite;
    sprite.texture = texture;
    sprite.size = {4.0f, 4.0f};
    tree.set_sprite(sprite_node, sprite);
    cogs::view::TextStyle style;
    style.font = font;
    tree.set_text(tree.create(fixture.world()), style, "waiting");

    const SpriteVector sprites = fixture.collect();
    REQUIRE(sprites.size() == 1);
    CHECK(sprites[0].texture ==
          &fixture.assets.get(cogs::assets::AssetHandle<cogs::assets::Texture>()).gpu);
}

TEST_CASE("the world's design size fits the window, centred, whatever the display scale") {
    ViewTree tree;
    tree.set_design_size({320.0f, 180.0f});
    tree.set_camera({{1000.0f, 500.0f}, 2.0f});
    for (const float display_scale : {1.0f, 2.0f}) {
        tree.set_metrics(metrics_at({1280.0f, 1000.0f}, display_scale)); // 4x wide, with bars
        check_vec(tree.window_to_view(ViewRoot::World, {640.0f, 500.0f}), {1000.0f, 500.0f});
        check_vec(tree.window_to_view(ViewRoot::World, {1280.0f, 500.0f}), {1080.0f, 500.0f});
        CHECK(tree.camera(ViewRoot::World).zoom == doctest::Approx(8.0f));
    }
}

TEST_CASE("the screen root covers the whole window in dp from its top left") {
    ViewTree tree;
    tree.set_design_size({320.0f, 180.0f}); // the screen ignores it
    const Vec2 window = {1501.0f, 900.0f};
    for (const float display_scale : {1.0f, 1.5f, 2.0f}) {
        for (const float ui_scale : {1.0f, 1.25f}) {
            CAPTURE(display_scale);
            CAPTURE(ui_scale);
            const float scale = display_scale * ui_scale;
            tree.set_metrics(metrics_at(window, display_scale, ui_scale));
            const Vec2 size = tree.screen_size();
            check_vec(size, {window.x / scale, window.y / scale});
            check_vec(tree.window_to_view(ViewRoot::Screen, {0.0f, 0.0f}), {0.0f, 0.0f});
            check_vec(tree.window_to_view(ViewRoot::Screen, window), size);
            check_vec(tree.window_to_view(ViewRoot::Screen, {300.0f, 60.0f}),
                      {300.0f / scale, 60.0f / scale});
            check_vec(tree.camera(ViewRoot::Screen).world_to_screen({10.0f, 20.0f}),
                      {10.0f * scale, 20.0f * scale});
        }
    }

    tree.set_metrics(metrics_at(window, 0.0f)); // SDL could not tell the display's scale
    check_vec(tree.screen_size(), window);
}

TEST_CASE("the safe rectangle is the screen inside its insets, in dp") {
    ViewTree tree;
    DisplayMetrics metrics = metrics_at({1200.0f, 800.0f}, 2.0f);
    tree.set_metrics(metrics);
    check_vec(tree.safe_rect().position, {0.0f, 0.0f});
    check_vec(tree.safe_rect().size, {600.0f, 400.0f});

    metrics.safe_insets = {100.0f, 20.0f, 60.0f, 40.0f};
    tree.set_metrics(metrics);
    check_vec(tree.safe_rect().position, {50.0f, 10.0f});
    check_vec(tree.safe_rect().size, {520.0f, 370.0f});

    metrics.safe_insets.right = 5000.0f; // eg a stale inset after the window shrank
    tree.set_metrics(metrics);
    CHECK(tree.safe_rect().size.x == 0.0f);
}

TEST_CASE("a sized node sits by its top left and turns and scales about its centre") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    const NodeHandle node = fixture.sized_box(fixture.world(), {100.0f, 50.0f}, {40.0f, 20.0f});
    const NodeHandle child = tree.create(node);
    tree.set_position(child, {10.0f, 5.0f});
    check_vec(tree.world_transform(node)->position, {100.0f, 50.0f});
    check_vec(tree.world_transform(child)->position, {110.0f, 55.0f});
    check_vec(fixture.collect()[0].position, {120.0f, 60.0f});
    check_vec(fixture.collect()[0].size, {40.0f, 20.0f});

    tree.set_scale(node, {2.0f, 2.0f});
    check_vec(fixture.collect()[0].position, {120.0f, 60.0f});
    check_vec(fixture.collect()[0].size, {80.0f, 40.0f});
    check_vec(tree.world_transform(node)->position, {80.0f, 40.0f});
    check_vec(tree.world_transform(child)->position, {100.0f, 50.0f});

    tree.set_rotation(node, quarter_turn);
    check_vec(fixture.collect()[0].position, {120.0f, 60.0f});
    // the corner is 40 left of and 20 above the centre, so turned it is 20 right and 40 above
    check_vec(tree.world_transform(node)->position, {140.0f, 20.0f});

    SUBCASE("a new size moves the centre, and the subtree with it") {
        tree.set_size(node, Vec2{80.0f, 20.0f});
        CHECK(tree.node_size(node)->x == 80.0f);
        check_vec(fixture.collect()[0].position, {140.0f, 60.0f});
        check_vec(tree.world_transform(node)->position, {160.0f, -20.0f});
        check_vec(tree.world_transform(child)->position, {150.0f, 0.0f});
    }
    SUBCASE("without a size the origin is the pivot again, and a box draws nothing") {
        tree.set_size(node, std::nullopt);
        CHECK_FALSE(tree.node_size(node).has_value());
        check_vec(tree.world_transform(node)->position, {100.0f, 50.0f});
        CHECK(fixture.collect().empty());
    }
    SUBCASE("under a turned, stretched parent the centre still lands where the parent puts it") {
        const NodeHandle parent = tree.create(fixture.world());
        tree.set_transform(parent, {{0.0f, 0.0f}, quarter_turn, {2.0f, 1.0f}});
        REQUIRE(tree.set_parent(node, parent));
        check_vec(fixture.collect()[0].position, {-60.0f, 240.0f});
    }
}

TEST_CASE("a sprite fills a sized node whatever its own size and pivot") {
    ViewFixture fixture;
    const NodeHandle node = fixture.tree.create(fixture.world());
    SpriteDrawable sprite;
    sprite.size = {3.0f, 3.0f};
    sprite.pivot = {1.0f, 0.0f};
    fixture.tree.set_sprite(node, sprite);
    fixture.tree.set_size(node, Vec2{40.0f, 20.0f});
    fixture.tree.set_position(node, {0.25f, 0.0f}); // the world does not snap
    check_vec(fixture.collect()[0].position, {20.25f, 10.0f});
    check_vec(fixture.collect()[0].size, {40.0f, 20.0f});
}

TEST_CASE("a box draws its fill, corners and border, faded and scaled with its node") {
    ViewFixture fixture;
    BoxDrawable box;
    box.fill = {1.0, 0.0, 0.0, 0.5};
    box.corner_radius = 6.0f;
    box.border_width = 2.0f;
    box.border_color = {0.0, 1.0, 0.0, 1.0};
    const NodeHandle node = fixture.sized_box(fixture.world(), {}, {40.0f, 20.0f}, box);
    fixture.tree.set_opacity(node, 0.5f);
    fixture.tree.set_scale(node, {-2.0f, 3.0f});
    const Sprite sprite = fixture.collect()[0];
    CHECK(sprite.shading == cogs::render::SpriteShading::Box);
    CHECK(sprite.texture == nullptr);
    CHECK(sprite.color.a == doctest::Approx(0.25));
    CHECK(sprite.border_color.a == doctest::Approx(0.5));
    CHECK(sprite.corner_radius == doctest::Approx(12.0f)); // by the smaller scale
    CHECK(sprite.border_width == doctest::Approx(4.0f));

    fixture.tree.set_tint(node, {0.0, 0.0, 1.0, 1.0});
    CHECK(fixture.tree.tint(node)->b == 1.0);
    CHECK(fixture.collect()[0].color.b == 1.0);
}

TEST_CASE("screen boxes snap their edges to whole pixels until they turn or scale") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    static constexpr float scale = 1.5f;
    tree.set_metrics(metrics_at({900.0f, 600.0f}, scale));
    BoxDrawable box;
    box.border_width = 1.0f;
    // 7 dp is 10.5 pixels, so the boxes' edges fall between pixels
    const NodeHandle left = fixture.sized_box(fixture.screen(), {7.0f, 0.3f}, {7.2f, 10.0f}, box);
    fixture.sized_box(fixture.screen(), {7.0f + 7.2f, 0.3f}, {0.1f, 10.0f}, box);

    const auto edges = [](const Sprite &sprite) {
        return Vec2{(sprite.position.x - sprite.size.x * 0.5f) * scale,
                    (sprite.position.x + sprite.size.x * 0.5f) * scale};
    };
    const SpriteVector snapped = fixture.collect(ViewRoot::Screen);
    check_vec(edges(snapped[0]), {11.0f, 21.0f}); // from 10.5 and 21.3
    check_vec(edges(snapped[1]), {21.0f, 22.0f}); // shares the edge, and never vanishes
    CHECK(snapped[0].border_width * scale == doctest::Approx(2.0f));
    check_vec(tree.world_transform(left)->position, {7.0f, 0.3f}); // only the drawing snaps

    tree.set_scale(left, {2.0f, 2.0f});
    check_vec(edges(fixture.collect(ViewRoot::Screen)[0]), {5.1f, 26.7f});
    tree.set_scale(left, {1.0f, 1.0f});
    tree.set_rotation(left, 0.1f);
    CHECK(fixture.collect(ViewRoot::Screen)[0].size.x == doctest::Approx(7.2f));

    tree.set_rotation(left, 0.0f);
    tree.set_size(left, std::nullopt);
    tree.set_sprite(left, {{}, {7.2f, 10.0f}, {}, {}, {0.0f, 0.0f}});
    check_vec(edges(fixture.collect(ViewRoot::Screen)[0]), {10.5f, 21.3f}); // unsized: as placed
}

TEST_CASE("text is placed inside a sized node, its baseline on a whole screen pixel") {
    ViewFixture fixture;
    ViewTree &tree = fixture.tree;
    cogs::view::TextStyle style;
    style.font = fixture.font();
    style.size = 20.0f;
    const cogs::render::FontMetrics &metrics = fixture.assets.get(style.font).metrics;
    const Vec2 text_size = cogs::render::measure_text(metrics, "H", style.size);
    const cogs::render::Glyph &glyph = *metrics.glyph(U'H');
    const Vec2 glyph_centre = {(glyph.plane.left + glyph.plane.right) * 0.5f * style.size,
                               (glyph.plane.top + glyph.plane.bottom) * 0.5f * style.size};
    // the text's left edge and baseline, from its one glyph
    const auto origin = [&](ViewRoot which) {
        const Sprite sprite = fixture.collect(which)[0];
        return Vec2{sprite.position.x - glyph_centre.x, sprite.position.y - glyph_centre.y};
    };

    const NodeHandle node = tree.create(fixture.world());
    tree.set_position(node, {10.3f, 20.3f});
    tree.set_size(node, Vec2{200.0f, 100.0f});
    tree.set_text(node, style, "H");
    const float ascent = metrics.ascender() * style.size;
    check_vec(origin(ViewRoot::World), {10.3f, 20.3f + ascent});

    style.horizontal = cogs::view::HorizontalAnchor::Right;
    style.vertical = cogs::view::VerticalAnchor::Middle;
    tree.set_text(node, style, "H");
    const Vec2 placed = {210.3f - text_size.x, 70.3f - text_size.y * 0.5f + ascent};
    check_vec(origin(ViewRoot::World), placed);

    constexpr float scale = 1.5f;
    tree.set_metrics(metrics_at({900.0f, 600.0f}, scale));
    REQUIRE(tree.set_parent(node, fixture.screen()));
    const Vec2 snapped = origin(ViewRoot::Screen);
    check_vec(snapped,
              {std::round(placed.x * scale) / scale, std::round(placed.y * scale) / scale});
}
