// A script's sprite on the GPU: the scripted app fixture's start() makes a green box, and the
// runtime's view tree draws it.

#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/audio/audio.h"
#include "cogs/core/arena.h"
#include "cogs/game/game_runtime.h"
#include "cogs/render/sprite_batch.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

TEST_CASE("a sprite a script creates is drawn") {
    constexpr cogs::render::Color black = {0.0, 0.0, 0.0, 1.0};
    constexpr cogs::render::Color green = {0.0, 1.0, 0.0, 1.0};
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, black);
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    REQUIRE(batch.create(renderer));
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader{renderer};
    cogs::assets::Assets assets{vfs, loader};
    cogs::audio::Audio audio;
    cogs::game::GameRuntime runtime(assets, audio);
    REQUIRE(runtime.load_file(std::string(COGS_TEST_SCRIPTED_APP_DIR) + "/scripted_app.lua"));
    runtime.frame(0);

    // the fixture's 64 by 64 design fills the target; its 16 by 16 box is centred on 32, 32
    constexpr float size = cogs::test::target_size;
    cogs::view::DisplayMetrics metrics;
    metrics.pixel_size = {size, size};
    runtime.tree().set_metrics(metrics);
    cogs::render::Image image =
        cogs::test::draw_frame(renderer, [&](cogs::render::RenderPass &pass) {
            runtime.tree().render(pass, batch, assets);
        });
    cogs::test::check_pixel(image, 32, 32, green);
    cogs::test::check_pixel(image, 25, 25, green);
    cogs::test::check_pixel(image, 22, 32, black);
    cogs::test::check_pixel(image, 2, 2, black);

    const std::vector<cogs::script::ScriptValue> corner = {std::int64_t{8}, std::int64_t{8}};
    REQUIRE(runtime.script().call("moveBox", corner).ok());
    arena.reset();
    image = cogs::test::draw_frame(renderer, [&](cogs::render::RenderPass &pass) {
        runtime.tree().render(pass, batch, assets);
    });
    cogs::test::check_pixel(image, 8, 8, green);
    cogs::test::check_pixel(image, 32, 32, black);
    cogs::test::check_no_device_errors(renderer);
}
