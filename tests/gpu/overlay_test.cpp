#include "gpu_test_support.h"

#include "cogs/core/arena.h"
#include "cogs/core/memory.h"
#include "cogs/debug/debug_host.h"
#include "cogs/render/sprite_batch.h"

#include <SDL3/SDL_events.h>
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>

namespace {

constexpr std::uint32_t frame_width = 640;
constexpr std::uint32_t frame_height = 480;
constexpr cogs::render::Color clear_color = {0.1, 0.2, 0.3, 1.0};
constexpr int settle_frames = 3;     // an auto-sized ImGui window measures itself before it shows
constexpr int panel_edge_pixels = 2; // the panel border's anti-aliased fringe

// A static scene, a backdrop and two squares, with the overlay drawn over it when it is visible.
struct OverlayScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    cogs::render::Camera2D camera;
    cogs::debug::DebugHost host;

    OverlayScene() {
        cogs::test::init_software_renderer(renderer, clear_color, frame_width, frame_height);
        REQUIRE(batch.create(renderer));
        camera.viewport = {static_cast<float>(frame_width), static_cast<float>(frame_height)};
        REQUIRE(host.init(nullptr, renderer));
    }

    cogs::render::Image draw() {
        arena.reset();
        for (int index = 0; index < 2; ++index) {
            cogs::render::Sprite square;
            square.position = {index == 0 ? 200.0f : -200.0f, index == 0 ? -150.0f : 100.0f};
            square.size = {160.0f, 120.0f};
            square.color = index == 0 ? cogs::render::Color{1.0, 0.5, 0.0, 1.0}
                                      : cogs::render::Color{0.2, 0.9, 0.4, 1.0};
            batch.draw(square);
        }
        cogs::StepResult step;
        step.ticks = 1;
        step.frame_ns = 16'666'667;
        return cogs::test::draw_frame(renderer, [this, &step](cogs::render::RenderPass &pass) {
            batch.flush(pass, camera);
            host.begin_frame(step);
            host.end_frame(pass);
        });
    }
};

bool inside(const cogs::debug::PanelRect &panel, std::uint32_t x, std::uint32_t y, int grow) {
    const float pixel_x = static_cast<float>(x) + 0.5f;
    const float pixel_y = static_cast<float>(y) + 0.5f;
    return pixel_x >= panel.x - grow && pixel_x < panel.x + panel.width + grow &&
           pixel_y >= panel.y - grow && pixel_y < panel.y + panel.height + grow;
}

bool same_pixel(const cogs::render::Image &first, const cogs::render::Image &second,
                std::uint32_t x, std::uint32_t y) {
    const std::size_t offset = (std::size_t{y} * first.width + x) * 4;
    return std::memcmp(&first.pixels[offset], &second.pixels[offset], 4) == 0;
}

SDL_Event key_down(SDL_Keycode key, bool repeat) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = key;
    event.key.repeat = repeat;
    return event;
}

} // namespace

TEST_CASE("the overlay changes the frame inside its panel and nothing outside it") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    CHECK(scene.host.panel_rect().width == 0.0f);

    scene.host.set_visible(true);
    cogs::render::Image with;
    for (int frame = 0; frame < settle_frames; ++frame) {
        with = scene.draw();
    }
    const cogs::debug::PanelRect panel = scene.host.panel_rect();
    CAPTURE(panel.x);
    CAPTURE(panel.y);
    CAPTURE(panel.width);
    CAPTURE(panel.height);
    REQUIRE(panel.width > 100.0f);
    REQUIRE(panel.height > 100.0f);
    REQUIRE(panel.x + panel.width <= frame_width);
    REQUIRE(panel.y + panel.height <= frame_height);
    REQUIRE(without.width == with.width);
    REQUIRE(without.height == with.height);

    std::uint64_t inside_pixels = 0;
    std::uint64_t inside_changed = 0;
    std::uint64_t outside_changed = 0;
    for (std::uint32_t y = 0; y < with.height; ++y) {
        for (std::uint32_t x = 0; x < with.width; ++x) {
            const bool changed = !same_pixel(without, with, x, y);
            if (inside(panel, x, y, 0)) {
                ++inside_pixels;
                inside_changed += changed ? 1 : 0;
            } else if (!inside(panel, x, y, panel_edge_pixels)) {
                outside_changed += changed ? 1 : 0;
            }
        }
    }
    CHECK(outside_changed == 0);
    // the panel's translucent background darkens every pixel under it
    CHECK(inside_changed * 10 >= inside_pixels * 9);

    scene.host.set_visible(false);
    const cogs::render::Image hidden_again = scene.draw();
    CHECK(hidden_again.pixels == without.pixels);
    CHECK(scene.host.panel_rect().width == 0.0f);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("the error panel shows with the overlay hidden, until it is hidden") {
    OverlayScene scene;
    const cogs::render::Image without = scene.draw();
    scene.host.show_error({"scene play update", "it broke", "stack traceback:\n\tplay.ts:3"});
    CHECK_FALSE(scene.host.visible());
    const cogs::render::Image with = scene.draw();
    CHECK(scene.host.error_panel_rect().width > 100.0f);
    CHECK(scene.host.panel_rect().width == 0.0f);
    CHECK(with.pixels != without.pixels);
    CHECK_FALSE(scene.host.take_resume());

    scene.host.hide_error();
    CHECK(scene.draw().pixels == without.pixels);
    CHECK(scene.host.error_panel_rect().width == 0.0f);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("ImGui's memory counts as ui and is returned at shutdown") {
    const std::uint64_t baseline = cogs::memory::stats()[cogs::MemCategory::ui].current_bytes;
    {
        OverlayScene scene;
        scene.host.set_visible(true);
        scene.draw();
        CHECK(cogs::memory::stats()[cogs::MemCategory::ui].current_bytes > baseline);
        scene.host.shutdown();
        CHECK(cogs::memory::stats()[cogs::MemCategory::ui].current_bytes == baseline);
        cogs::test::check_no_device_errors(scene.renderer);
    }
}

TEST_CASE("F1 toggles the overlay; a held key's repeats do not") {
    cogs::debug::DebugHost host;
    CHECK_FALSE(host.visible());
    CHECK(host.process_event(key_down(SDLK_F1, false)));
    CHECK(host.visible());
    CHECK(host.process_event(key_down(SDLK_F1, true)) == false);
    CHECK(host.visible());
    CHECK_FALSE(host.process_event(key_down(SDLK_F2, false)));
    CHECK(host.process_event(key_down(SDLK_F1, false)));
    CHECK_FALSE(host.visible());
}

TEST_CASE("the overlay needs a ready renderer") {
    cogs::render::Renderer renderer; // never initialised
    cogs::debug::DebugHost host;
    CHECK_FALSE(host.init(nullptr, renderer));
    CHECK_FALSE(host.initialised());
    host.set_visible(true);
    CHECK_FALSE(host.begin_frame(cogs::StepResult{}));
}
