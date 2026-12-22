#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/core/arena.h"
#include "cogs/render/sprite_batch.h"
#include "cogs/ui/layout_pass.h"
#include "cogs/view/view_tree.h"

#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

using cogs::test::target_size;
using cogs::view::NodeHandle;
using cogs::view::ViewRoot;

namespace {

constexpr cogs::render::Color black = {0.0, 0.0, 0.0, 1.0};
constexpr cogs::render::Color red = {1.0, 0.0, 0.0, 1.0};
constexpr cogs::render::Color green = {0.0, 1.0, 0.0, 1.0};
constexpr cogs::render::Color blue = {0.0, 0.0, 1.0, 1.0};
constexpr float quarter_turn = 1.5707963f;
constexpr float half_target = target_size / 2.0f;

// A view tree drawn on a software renderer whose window and design size are the target, so
// screen coordinates are pixels.
struct ViewScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader{renderer};
    cogs::assets::Assets assets{vfs, loader};
    cogs::view::ViewTree tree;

    ViewScene() {
        cogs::test::init_software_renderer(renderer, black);
        REQUIRE(batch.create(renderer));
        tree.set_design_size({static_cast<float>(target_size), static_cast<float>(target_size)});
        set_display_scale(1.0f);
    }

    void set_display_scale(float scale) {
        cogs::view::DisplayMetrics metrics;
        metrics.pixel_size = {static_cast<float>(target_size), static_cast<float>(target_size)};
        metrics.display_scale = scale;
        tree.set_metrics(metrics);
    }

    NodeHandle box(NodeHandle parent, cogs::view::Vec2 position, cogs::view::Vec2 size,
                   const cogs::render::Color &tint, std::int32_t layer = 0) {
        const NodeHandle node = tree.create(parent);
        cogs::view::SpriteDrawable sprite;
        sprite.size = size;
        sprite.tint = tint;
        tree.set_sprite(node, sprite);
        tree.set_position(node, position);
        tree.set_layer(node, layer);
        return node;
    }

    cogs::assets::AssetHandle<cogs::assets::Font> load_font() {
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        const auto font = assets.load<cogs::assets::Font>(cogs::AssetId("fonts/inter"),
                                                          cogs::assets::AssetScope::Global);
        const std::uint64_t deadline = SDL_GetTicks() + 10000;
        while (assets.loading_count() > 0 && SDL_GetTicks() < deadline) {
            SDL_Delay(1);
            assets.pump();
        }
        REQUIRE(assets.state(font) == cogs::assets::AssetState::Ready);
        return font;
    }

    cogs::render::Image draw() {
        arena.reset();
        return cogs::test::draw_frame(
            renderer, [&](cogs::render::RenderPass &pass) { tree.render(pass, batch, assets); });
    }
};

} // namespace

TEST_CASE("a sprite rotates about its pivot under a scaled parent") {
    ViewScene scene;
    const NodeHandle parent = scene.tree.create(scene.tree.root(ViewRoot::Screen));
    scene.tree.set_transform(parent, {{16.0f, 16.0f}, 0.0f, {2.0f, 2.0f}});
    const NodeHandle bar = scene.box(parent, {0.0f, 0.0f}, {16.0f, 4.0f}, red);
    cogs::view::SpriteDrawable sprite;
    sprite.size = {16.0f, 4.0f};
    sprite.tint = red;
    sprite.pivot = {0.0f, 0.5f}; // the left end's middle
    scene.tree.set_sprite(bar, sprite);
    scene.tree.set_rotation(bar, quarter_turn); // clockwise: the bar hangs down from 16, 16

    const cogs::render::Image image = scene.draw();
    cogs::test::check_pixel(image, 16, 20, red);
    cogs::test::check_pixel(image, 16, 44, red);   // 32 pixels long at scale 2
    cogs::test::check_pixel(image, 16, 50, black); // and no longer
    cogs::test::check_pixel(image, 24, 17, black); // where the unrotated bar would be
    cogs::test::check_pixel(image, 16, 12, black); // nothing above the pivot
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("opacity multiplies down the tree") {
    ViewScene scene;
    const NodeHandle parent = scene.tree.create(scene.tree.root(ViewRoot::Screen));
    scene.tree.set_opacity(parent, 0.5f);
    const NodeHandle child =
        scene.box(parent, {half_target, half_target}, {32.0f, 32.0f}, {1.0, 1.0, 1.0, 1.0});
    scene.tree.set_opacity(child, 0.5f);
    const cogs::render::Image image = scene.draw();
    cogs::test::check_pixel(image, 32, 32, {0.25, 0.25, 0.25, 1.0});
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("layers order sprites across branches whatever the tree order") {
    ViewScene scene;
    const NodeHandle screen = scene.tree.root(ViewRoot::Screen);
    const NodeHandle low_branch = scene.tree.create(screen);
    const NodeHandle high_branch = scene.tree.create(screen);
    scene.box(high_branch, {28.0f, 28.0f}, {24.0f, 24.0f}, blue, 1);
    scene.box(low_branch, {40.0f, 40.0f}, {24.0f, 24.0f}, red, 2);
    scene.box(low_branch, {26.0f, 26.0f}, {4.0f, 4.0f}, green, 1); // ties with blue, earlier
    const cogs::render::Image image = scene.draw();
    cogs::test::check_pixel(image, 34, 34, red);  // red's layer wins the overlap
    cogs::test::check_pixel(image, 20, 20, blue); // blue alone
    cogs::test::check_pixel(image, 26, 26, blue); // green is first in tree order, so under blue
    cogs::test::check_pixel(image, 50, 50, red);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("the screen draws over the world, each through its own camera") {
    ViewScene scene;
    // world 1000, 1000 is at the centre at zoom 2: a 16-unit box covers 32 pixels
    scene.tree.set_camera({{1000.0f, 1000.0f}, 2.0f});
    scene.box(scene.tree.root(ViewRoot::World), {1000.0f, 1000.0f}, {16.0f, 16.0f}, red, 100);
    scene.box(scene.tree.root(ViewRoot::Screen), {8.0f, 8.0f}, {16.0f, 16.0f}, green, -100);
    scene.box(scene.tree.root(ViewRoot::Screen), {half_target, half_target}, {4.0f, 4.0f}, blue,
              -100);
    const cogs::render::Image image = scene.draw();
    cogs::test::check_pixel(image, 20, 20, red); // the world box reaches 16 to 48
    cogs::test::check_pixel(image, 46, 46, red);
    cogs::test::check_pixel(image, 56, 56, black); // outside it
    cogs::test::check_pixel(image, 4, 4, green);   // the screen box at screen 8, 8
    cogs::test::check_pixel(image, 32, 32, blue);  // over the world despite its lower layer
    CHECK(scene.renderer.frame_stats().draw_calls == 2);
    CHECK(scene.renderer.frame_stats().sprites == 3);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a sized box at a fractional scale has crisp edges") {
    ViewScene scene;
    scene.set_display_scale(1.5f);
    const NodeHandle node = scene.tree.create(scene.tree.root(ViewRoot::Screen));
    cogs::view::BoxDrawable box;
    box.fill = red;
    box.border_width = 1.0f; // 1.5 pixels, drawn as 2
    box.border_color = blue;
    scene.tree.set_box(node, box);
    scene.tree.set_position(node, {7.0f, 7.0f});               // 10.5 pixels, drawn from 11
    scene.tree.set_size(node, cogs::view::Vec2{20.3f, 20.3f}); // to 40.95, drawn to 41
    const cogs::render::Image image = scene.draw();
    for (const bool across : {true, false}) {
        const auto check = [&](std::uint32_t along, const cogs::render::Color &expected) {
            cogs::test::check_pixel(image, across ? along : 24, across ? 24 : along, expected);
        };
        check(10, black);
        check(11, blue);
        check(12, blue);
        check(13, red);
        check(38, red);
        check(39, blue);
        check(40, blue);
        check(41, black);
    }
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a laid-out panel draws around its wrapped text") {
    ViewScene scene;
    cogs::view::LayoutStyle panel_style;
    panel_style.anchor = {cogs::view::HorizontalAnchor::Centre, cogs::view::VerticalAnchor::Middle};
    panel_style.width = cogs::view::LayoutLength::fixed(48.0f);
    panel_style.padding = {6.0f, 6.0f, 6.0f, 6.0f};
    const NodeHandle panel = scene.tree.create(scene.tree.root(ViewRoot::Screen));
    scene.tree.set_layout(panel, panel_style);
    cogs::view::BoxDrawable box;
    box.fill = blue;
    scene.tree.set_box(panel, box);

    const NodeHandle label = scene.tree.create(panel);
    cogs::view::LayoutStyle label_style;
    label_style.width = cogs::view::LayoutLength::grow();
    scene.tree.set_layout(label, label_style);
    cogs::view::TextStyle text;
    text.font = scene.load_font();
    text.size = 14.0f;
    text.color = green;
    text.horizontal = cogs::view::HorizontalAnchor::Centre;
    scene.tree.set_text(label, text, "HH HH"); // 20 pixels a word, in 36
    cogs::ui::LayoutPass layout;
    REQUIRE(layout.run(scene.tree, scene.assets));

    const float height = scene.tree.node_size(panel)->y;
    CHECK(height > 40.0f); // two lines
    CHECK(height < 56.0f);
    const cogs::render::Image image = scene.draw();
    const auto top = static_cast<std::uint32_t>(half_target - height / 2.0f);
    cogs::test::check_pixel(image, 32, top - 2, black);
    cogs::test::check_pixel(image, 32, top + 2, blue); // the padding
    cogs::test::check_pixel(image, 6, 32, black);
    cogs::test::check_pixel(image, 10, 32, blue);
    cogs::test::check_pixel(image, 53, 32, blue);
    cogs::test::check_pixel(image, 57, 32, black);
    // text in both halves, and none outside the padding
    std::uint32_t green_above = 0;
    std::uint32_t green_below = 0;
    for (std::uint32_t y = 0; y < target_size; ++y) {
        for (std::uint32_t x = 0; x < target_size; ++x) {
            if (image.pixels[(std::size_t{y} * image.width + x) * 4 + 1] > 128) {
                ++(y < target_size / 2 ? green_above : green_below);
                CHECK(x >= 14);
                CHECK(x < 50);
            }
        }
    }
    CHECK(green_above > 20);
    CHECK(green_below > 20);
    cogs::test::check_no_device_errors(scene.renderer);
}
