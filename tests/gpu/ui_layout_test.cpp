// Layout from TypeScript to pixels: the ui_layout fixture's panel, laid out by the ui module.

#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/audio/audio.h"
#include "cogs/core/arena.h"
#include "cogs/game/game_runtime.h"
#include "cogs/render/sprite_batch.h"
#include "cogs/ui/ui_module.h"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("a panel a script lays out is drawn where the ui module puts it") {
    constexpr cogs::render::Color black = {0.0, 0.0, 0.0, 1.0};
    constexpr cogs::render::Color red = {1.0, 0.0, 0.0, 1.0};
    constexpr cogs::render::Color green = {0.0, 1.0, 0.0, 1.0};
    constexpr cogs::render::Color blue = {0.0, 0.0, 1.0, 1.0};
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, black);
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    REQUIRE(batch.create(renderer));
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader{renderer};
    cogs::assets::Assets assets{vfs, loader};
    cogs::audio::Audio audio;
    cogs::game::GameRuntimeOptions options;
    options.modules = {&cogs::ui::make_ui_module};
    cogs::game::GameRuntime runtime(assets, audio, options);
    constexpr float size = cogs::test::target_size;
    cogs::view::DisplayMetrics metrics;
    metrics.pixel_size = {size, size}; // a pixel per dp
    runtime.tree().set_metrics(metrics);
    REQUIRE(runtime.load_file(std::string(COGS_TEST_UI_LAYOUT_DIR) + "/ui_layout.lua"));

    const auto draw = [&] {
        runtime.frame(0);
        arena.reset();
        return cogs::test::draw_frame(renderer, [&](cogs::render::RenderPass &pass) {
            runtime.tree().render(pass, batch, assets);
        });
    };
    // the panel's 40 dp from 12, 12; inside its padding two 14 dp shares, 4 apart
    cogs::render::Image image = draw();
    cogs::test::check_pixel(image, 10, 32, black);
    cogs::test::check_pixel(image, 14, 32, red);
    cogs::test::check_pixel(image, 17, 32, green);
    cogs::test::check_pixel(image, 28, 46, green);
    cogs::test::check_pixel(image, 32, 32, red);
    cogs::test::check_pixel(image, 35, 17, blue);
    cogs::test::check_pixel(image, 46, 32, blue);
    cogs::test::check_pixel(image, 50, 32, red);
    cogs::test::check_pixel(image, 32, 54, black);

    REQUIRE(runtime.script().call("moveToCorner").ok());
    image = draw();
    cogs::test::check_pixel(image, 14, 32, black);
    cogs::test::check_pixel(image, 62, 62, red);
    cogs::test::check_pixel(image, 30, 40, green);

    REQUIRE(runtime.script().call("release").ok());
    image = draw();
    cogs::test::check_pixel(image, 1, 1, red); // the boxes keep their sizes and places in it
    cogs::test::check_pixel(image, 5, 5, green);
    cogs::test::check_pixel(image, 62, 62, black);
    CHECK(runtime.error_count() == 0);
    cogs::test::check_no_device_errors(renderer);
}
