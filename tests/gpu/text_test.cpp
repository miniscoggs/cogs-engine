#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/core/arena.h"
#include "cogs/render/sprite_batch.h"
#include "cogs/render/text.h"

#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

using namespace cogs::literals;

namespace {

constexpr std::uint32_t target_width = 384;
constexpr std::uint32_t target_height = 112;
constexpr cogs::render::Color black = {0.0, 0.0, 0.0, 1.0};
constexpr cogs::render::Color white = {1.0, 1.0, 1.0, 1.0};
constexpr std::uint64_t pump_timeout_ms = 10000;
constexpr cogs::render::Vec2 text_origin = {8.0f, 8.0f};

// White text on black through the engine's own font loading, on a camera that shows the target
// pixel for pixel with world 0,0 at the top left.
struct TextScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{256 * 1024};
    cogs::render::SpriteBatch sprites{arena};
    cogs::render::TextBatch text{sprites};
    cogs::render::Camera2D camera;
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader{renderer};
    cogs::assets::Assets assets{vfs, loader};
    cogs::assets::AssetHandle<cogs::assets::Font> font;

    TextScene() {
        cogs::test::init_software_renderer(renderer, black, target_width, target_height);
        REQUIRE(sprites.create(renderer));
        camera.position = {target_width / 2.0f, target_height / 2.0f};
        camera.viewport = {static_cast<float>(target_width), static_cast<float>(target_height)};
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        font =
            assets.load<cogs::assets::Font>("fonts/inter"_asset, cogs::assets::AssetScope::Global);
        const std::uint64_t deadline = SDL_GetTicks() + pump_timeout_ms;
        assets.pump();
        while (assets.loading_count() > 0 && SDL_GetTicks() < deadline) {
            SDL_Delay(1);
            assets.pump();
        }
        REQUIRE(assets.state(font) == cogs::assets::AssetState::Ready);
    }

    const cogs::render::FontMetrics &metrics() const { return assets.get(font).metrics; }

    template <typename Submit> cogs::render::Image draw(Submit submit) {
        arena.reset();
        const cogs::assets::Font &loaded = assets.get(font);
        text.set_font(loaded.metrics, assets.get(loaded.atlas).gpu);
        submit(text);
        return cogs::test::draw_frame(
            renderer, [this](cogs::render::RenderPass &pass) { sprites.flush(pass, camera); });
    }
};

// Coverage of white-on-black text, read from the red channel, inside and outside a box.
struct Coverage {
    std::uint32_t box_pixels = 0;
    std::uint32_t covered = 0; // inside the box, any coverage
    std::uint32_t partial = 0; // inside the box, neither empty nor full
    std::uint32_t outside = 0; // covered pixels outside the box
};

// `min` and `max` are the box's corners in pixels; pixels it cuts count as inside
Coverage measure_coverage(const cogs::render::Image &image, cogs::render::Vec2 min,
                          cogs::render::Vec2 max) {
    const auto left = static_cast<std::uint32_t>(std::floor(min.x));
    const auto top = static_cast<std::uint32_t>(std::floor(min.y));
    const auto right = static_cast<std::uint32_t>(std::ceil(max.x));
    const auto bottom = static_cast<std::uint32_t>(std::ceil(max.y));
    Coverage coverage;
    for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const std::uint8_t red = image.pixels[(std::size_t{y} * image.width + x) * 4];
            const bool inside = x >= left && x < right && y >= top && y < bottom;
            if (!inside) {
                coverage.outside += red > 0 ? 1 : 0;
                continue;
            }
            ++coverage.box_pixels;
            coverage.covered += red > 0 ? 1 : 0;
            coverage.partial += red > 0 && red < 255 ? 1 : 0;
        }
    }
    return coverage;
}

double fraction(std::uint32_t count, std::uint32_t total) {
    return total == 0 ? 0.0 : static_cast<double>(count) / static_cast<double>(total);
}

} // namespace

TEST_CASE("text covers part of its layout box, nothing outside it, and stays crisp when large") {
    TextScene scene;
    constexpr std::string_view line = "Cogs 1234";
    for (float size : {16.0f, 64.0f}) {
        CAPTURE(size);
        cogs::render::Vec2 box;
        const cogs::render::Image image = scene.draw([&](cogs::render::TextBatch &text) {
            box = text.draw(line, text_origin, size, white);
        });
        REQUIRE(box.x < target_width - text_origin.x);
        REQUIRE(box.y < target_height - text_origin.y);
        const Coverage coverage =
            measure_coverage(image, text_origin, {text_origin.x + box.x, text_origin.y + box.y});
        const double covered = fraction(coverage.covered, coverage.box_pixels);
        const double partial = fraction(coverage.partial, coverage.box_pixels);
        CAPTURE(covered);
        CAPTURE(partial);
        CHECK(covered >= 0.08);
        CHECK(covered <= 0.60);
        CHECK(coverage.outside == 0);
        if (size == 64.0f) {
            CHECK(partial <= 0.15); // the crispness check: edges about a pixel wide
        }
        CHECK(scene.renderer.frame_stats().draw_calls == 1);
    }
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a glyph the font lacks draws an outlined box") {
    TextScene scene;
    constexpr float size = 64.0f;
    // U+20AC EURO SIGN is not in the atlas
    cogs::render::TextLayout layout;
    cogs::render::layout_text(scene.metrics(), "\xE2\x82\xAC", text_origin, size, layout);
    REQUIRE(layout.quads.size() == 1);
    REQUIRE(layout.quads[0].fallback);
    const cogs::render::Vec2 centre = layout.quads[0].position;
    const cogs::render::Vec2 half = {layout.quads[0].size.x / 2.0f, layout.quads[0].size.y / 2.0f};
    const cogs::render::Image image = scene.draw([&](cogs::render::TextBatch &text) {
        text.draw("\xE2\x82\xAC", text_origin, size, white);
    });
    const auto pixel_at = [](float coordinate) { return static_cast<std::uint32_t>(coordinate); };
    // just inside each edge is covered; the middle is not
    cogs::test::check_pixel(image, pixel_at(centre.x - half.x + 1.0f), pixel_at(centre.y), white);
    cogs::test::check_pixel(image, pixel_at(centre.x + half.x - 2.0f), pixel_at(centre.y), white);
    cogs::test::check_pixel(image, pixel_at(centre.x), pixel_at(centre.y - half.y + 1.0f), white);
    cogs::test::check_pixel(image, pixel_at(centre.x), pixel_at(centre.y + half.y - 2.0f), white);
    cogs::test::check_pixel(image, pixel_at(centre.x), pixel_at(centre.y), black);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("text and its shadow on the layer below share one draw") {
    TextScene scene;
    scene.draw([](cogs::render::TextBatch &text) {
        text.draw("shadow", {10.0f, 10.0f}, 24.0f, black, 1);
        text.draw("shadow", {8.0f, 8.0f}, 24.0f, white, 2);
    });
    CHECK(scene.renderer.frame_stats().draw_calls == 1); // one texture and shading throughout
    CHECK(scene.renderer.frame_stats().sprites == 12);
    cogs::test::check_no_device_errors(scene.renderer);
}
