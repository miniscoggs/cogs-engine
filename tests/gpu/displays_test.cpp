// The view tree and assets displays, drawn over a small tree.

#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/core/arena.h"
#include "cogs/debug/assets.h"
#include "cogs/debug/debug_host.h"
#include "cogs/debug/view.h"
#include "cogs/render/sprite_batch.h"
#include "cogs/view/view_tree.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <doctest/doctest.h>
#include <imgui.h>

#include <cstdint>
#include <memory>

using namespace cogs::literals;
using cogs::assets::AssetScope;
using cogs::assets::Texture;
using cogs::view::NodeHandle;
using cogs::view::Vec2;
using cogs::view::ViewRoot;
using cogs::view::ViewTree;

namespace {

constexpr std::uint32_t frame_width = 1000;
constexpr std::uint32_t frame_height = 640;
constexpr cogs::render::Color background = {0.1, 0.2, 0.3, 1.0};
constexpr cogs::render::Color box_color = {0.0, 0.0, 1.0, 1.0};
constexpr int settle_frames = 3;

// a box on the screen and a cog in the world, both to the right of where the windows open
constexpr Vec2 box_position = {700.0f, 100.0f};
constexpr Vec2 box_size = {120.0f, 80.0f};
constexpr Vec2 cog_centre = {800.0f, 400.0f}; // in pixels
constexpr float cog_size = 64.0f;

struct DisplaysScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader{renderer};
    cogs::assets::Assets assets{vfs, loader};
    std::unique_ptr<ViewTree> tree;
    cogs::debug::DebugHost host;

    DisplaysScene() {
        cogs::test::init_software_renderer(renderer, background, frame_width, frame_height);
        REQUIRE(batch.create(renderer));
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        make_tree();
        cogs::debug::register_view(host, [this] { return tree.get(); }, assets);
        cogs::debug::register_assets(host, assets);
        REQUIRE(host.init(nullptr, renderer));
    }

    void make_tree() {
        tree = std::make_unique<ViewTree>();
        const Vec2 frame = {static_cast<float>(frame_width), static_cast<float>(frame_height)};
        cogs::view::DisplayMetrics metrics;
        metrics.pixel_size = frame;
        tree->set_metrics(metrics);
        tree->set_design_size(frame);
        tree->set_camera({{frame.x * 0.5f, frame.y * 0.5f}, 1.0f});

        const NodeHandle panel = tree->create(tree->root(ViewRoot::Screen));
        const NodeHandle box = tree->create(panel);
        tree->set_position(box, box_position);
        tree->set_size(box, box_size);
        cogs::view::BoxDrawable drawable;
        drawable.fill = box_color;
        tree->set_box(box, drawable);
        const NodeHandle text = tree->create(panel);
        tree->set_text(text, {}, "Score 10");
        tree->set_visible(text, false);

        const NodeHandle cog = tree->create(tree->root(ViewRoot::World));
        cogs::view::SpriteDrawable sprite;
        sprite.texture = assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
        sprite.size = {cog_size, cog_size};
        tree->set_sprite(cog, sprite);
        tree->set_position(cog, cog_centre);
    }

    cogs::render::Image draw(int frames = 1) {
        cogs::render::Image image;
        for (int frame = 0; frame < frames; ++frame) {
            arena.reset();
            image = cogs::test::draw_frame(renderer, [this](cogs::render::RenderPass &pass) {
                tree->render(pass, batch, assets);
                host.begin_frame({});
                host.end_frame(pass);
            });
        }
        return image;
    }

    void press(float x, float y) {
        ImGuiIO &io = ImGui::GetIO();
        io.AddMousePosEvent(x, y);
        draw();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        draw();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        draw();
    }

    // the checkbox is the first line of the window
    void press_checkbox() {
        const cogs::debug::PanelRect rect = host.window_rect("view");
        press(rect.x + 18.0f, rect.y + 37.0f);
    }

    bool claims_press(Vec2 point) {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.down = true;
        event.button.x = point.x;
        event.button.y = point.y;
        const bool claimed = host.claims_input(event);
        event.type = SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.down = false;
        host.claims_input(event);
        return claimed;
    }
};

bool is_outline(const cogs::render::Image &image, float x, float y) {
    const std::size_t index =
        (static_cast<std::size_t>(y) * image.width + static_cast<std::size_t>(x)) * 4;
    return image.pixels[index] > 200 && image.pixels[index + 1] > 150 &&
           image.pixels[index + 2] < 100;
}

} // namespace

TEST_CASE("the view tree and assets displays draw over a small tree") {
    DisplaysScene scene;
    const std::uint64_t deadline = SDL_GetTicks() + 10000;
    while (scene.assets.loading_count() > 0 && SDL_GetTicks() < deadline) {
        SDL_Delay(1);
        scene.assets.pump();
    }
    scene.assets.load<Texture>("sprites/absent"_asset, AssetScope::Global);
    const cogs::render::Image without = scene.draw();
    for (const char *name : {"view", "assets"}) {
        CAPTURE(name);
        CHECK(scene.host.show_window(name));
        CHECK(scene.draw(settle_frames).pixels != without.pixels);
        CHECK(scene.host.window_rect(name).width > 0.0f);
        scene.host.show_window(name, false);
        CHECK(scene.draw().pixels == without.pixels);
    }
    scene.host.show_window("view");
    scene.host.show_window("assets");
    scene.draw(settle_frames);
    CHECK(scene.host.window_rect("view").width > 0.0f);
    CHECK(scene.host.window_rect("assets").width > 0.0f);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a click on the game selects and outlines the node under it only while asked to") {
    DisplaysScene scene;
    scene.host.show_window("view");
    scene.draw(settle_frames);
    const Vec2 box_middle = {box_position.x + 0.5f * box_size.x, box_position.y + 0.5f * box_size.y};
    const Vec2 empty = {900.0f, 600.0f};
    scene.press(box_middle.x, box_middle.y);
    CHECK_FALSE(is_outline(scene.draw(), box_middle.x, box_position.y));
    CHECK_FALSE(scene.claims_press(box_middle));

    scene.press_checkbox();
    scene.draw();
    CHECK(scene.claims_press(box_middle)); // so the game does not act on it
    scene.press(box_middle.x, box_middle.y);
    cogs::render::Image image = scene.draw();
    CHECK(is_outline(image, box_middle.x, box_position.y));
    CHECK(is_outline(image, box_position.x, box_middle.y));
    CHECK_FALSE(is_outline(image, box_middle.x, box_middle.y));

    scene.press(cog_centre.x, cog_centre.y); // a sprite with no node size
    image = scene.draw();
    CHECK(is_outline(image, cog_centre.x, cog_centre.y - 0.5f * cog_size));
    CHECK_FALSE(is_outline(image, box_middle.x, box_position.y));

    scene.press(empty.x, empty.y);
    CHECK_FALSE(is_outline(scene.draw(), cog_centre.x, cog_centre.y - 0.5f * cog_size));

    scene.press(box_middle.x, box_middle.y);
    scene.make_tree(); // as a hot reload does: the same handles, other nodes
    CHECK_FALSE(is_outline(scene.draw(), box_middle.x, box_position.y));

    scene.press_checkbox();
    scene.draw();
    CHECK_FALSE(scene.claims_press(box_middle));
    cogs::test::check_no_device_errors(scene.renderer);
}
