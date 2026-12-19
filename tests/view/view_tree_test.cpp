// GPU-free: the view tree's transforms, draw order, destruction, stale handles and reparenting,
// read back through collect().

#include "cogs/view/view_tree.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

using namespace cogs::literals;
using cogs::render::Sprite;
using cogs::render::SpriteVector;
using cogs::view::NodeHandle;
using cogs::view::SpriteDrawable;
using cogs::view::Transform;
using cogs::view::Vec2;
using cogs::view::ViewRoot;
using cogs::view::ViewTree;

namespace {

constexpr float quarter_turn = 1.5707963f;

// Decodes nothing and uploads nowhere: every load fails, so assets stand in as the placeholder.
class NoTextureLoader final : public cogs::assets::TextureLoader {
  public:
    bool decode(std::span<const std::uint8_t>, cogs::assets::DecodedImage &,
                std::string &error) const override {
        error = "no decoding in these tests";
        return false;
    }
    bool upload(const cogs::assets::DecodedImage &, cogs::assets::Texture &,
                std::string &) override {
        return true;
    }
};

struct ViewFixture {
    cogs::assets::Vfs vfs{{0}};
    NoTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    ViewTree tree;

    NodeHandle world() const { return tree.root(ViewRoot::World); }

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

TEST_CASE("the design size fits the window, centred, for both roots") {
    ViewTree tree;
    tree.set_design_size({320.0f, 180.0f});
    tree.set_camera({{1000.0f, 500.0f}, 2.0f});
    const Vec2 window = {1280.0f, 1000.0f}; // 4x wide, bars above and below
    check_vec(tree.window_to_view(ViewRoot::Screen, {640.0f, 500.0f}, window), {160.0f, 90.0f});
    check_vec(tree.window_to_view(ViewRoot::Screen, {0.0f, 140.0f}, window), {0.0f, 0.0f});
    check_vec(tree.window_to_view(ViewRoot::World, {640.0f, 500.0f}, window), {1000.0f, 500.0f});
    check_vec(tree.window_to_view(ViewRoot::World, {1280.0f, 500.0f}, window), {1080.0f, 500.0f});
    CHECK(tree.camera(ViewRoot::World, window).zoom == doctest::Approx(8.0f));
}
