#include "gpu_test_support.h"

#include "cogs/core/arena.h"
#include "cogs/render/resources.h"
#include "cogs/render/sprite_batch.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>

using cogs::test::target_size;

namespace {

constexpr cogs::render::Color clear_color = {0.0, 0.0, 0.0, 1.0};
constexpr cogs::render::Color red = {1.0, 0.0, 0.0, 1.0};
constexpr cogs::render::Color blue = {0.0, 0.0, 1.0, 1.0};
constexpr float half_target = target_size / 2.0f;
constexpr double quarter_turn = 1.5707963267948966;

// A batch on a software renderer whose camera shows the target pixel for pixel, world 0,0 at the
// top left.
struct SpriteScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    cogs::render::Camera2D camera;

    SpriteScene() {
        cogs::test::init_software_renderer(renderer, clear_color);
        REQUIRE(batch.create(renderer));
        camera.position = {half_target, half_target};
        camera.viewport = {static_cast<float>(target_size), static_cast<float>(target_size)};
    }

    template <typename Submit> cogs::render::Image draw(Submit submit) {
        arena.reset();
        submit(batch);
        return cogs::test::draw_frame(
            renderer, [this](cogs::render::RenderPass &pass) { batch.flush(pass, camera); });
    }
};

cogs::render::Sprite square(float x, float y, float size, const cogs::render::Color &color,
                            std::int32_t layer) {
    cogs::render::Sprite sprite;
    sprite.position = {x, y};
    sprite.size = {size, size};
    sprite.color = color;
    sprite.layer = layer;
    return sprite;
}

} // namespace

TEST_CASE("the higher layer wins where sprites overlap, whichever was submitted first") {
    SpriteScene scene;
    const cogs::render::Sprite top = square(28, 28, 24, red, 2);
    const cogs::render::Sprite bottom = square(36, 36, 24, blue, 1);
    for (bool top_first : {true, false}) {
        CAPTURE(top_first);
        cogs::render::Image image = scene.draw([&](cogs::render::SpriteBatch &batch) {
            batch.draw(top_first ? top : bottom);
            batch.draw(top_first ? bottom : top);
        });
        cogs::test::check_pixel(image, 32, 32, red);  // the overlap
        cogs::test::check_pixel(image, 20, 20, red);  // top alone
        cogs::test::check_pixel(image, 44, 44, blue); // bottom alone
        cogs::test::check_pixel(image, 4, 60, clear_color);
        CHECK(scene.renderer.frame_stats().sprites == 2);
    }
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a rotated sprite covers the pixels its rotation moves it to") {
    SpriteScene scene;
    cogs::render::Sprite bar = square(half_target, half_target, 0, red, 0);
    bar.size = {48, 6};
    bar.rotation = static_cast<float>(quarter_turn / 2.0); // clockwise on screen, y down
    cogs::render::Image image =
        scene.draw([&bar](cogs::render::SpriteBatch &batch) { batch.draw(bar); });
    cogs::test::check_pixel(image, 46, 46, red);         // down and right of the centre
    cogs::test::check_pixel(image, 18, 18, red);         // up and left
    cogs::test::check_pixel(image, 46, 18, clear_color); // where an anticlockwise turn would be
    cogs::test::check_pixel(image, 52, 32, clear_color); // where the unrotated bar would be
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("a textured sprite samples its texture and blends premultiplied") {
    SpriteScene scene;
    // 2x2 red, green / blue, white, filtered linearly; near the corners only one texel shows
    const std::array<std::uint8_t, 16> texels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    cogs::render::Texture texture = cogs::render::Texture::create(scene.renderer, 2, 2);
    texture.write(texels.data(), texels.size());
    cogs::render::Sprite full =
        square(half_target, half_target, target_size, {1.0, 1.0, 1.0, 1.0}, 0);
    full.texture = &texture;
    const cogs::render::Sprite half_white = square(10, 54, 8, {1.0, 1.0, 1.0, 0.5}, 1);
    cogs::render::Image image = scene.draw([&](cogs::render::SpriteBatch &batch) {
        batch.draw(half_white); // submitted first, drawn second
        batch.draw(full);
    });
    cogs::test::check_pixel(image, 2, 2, red);
    cogs::test::check_pixel(image, 61, 2, {0.0, 1.0, 0.0, 1.0});
    cogs::test::check_pixel(image, 2, 61, blue);
    cogs::test::check_pixel(image, 61, 61, {1.0, 1.0, 1.0, 1.0});
    cogs::test::check_pixel(image, 10, 54, {0.5, 0.5, 1.0, 1.0}); // half white over blue
    CHECK(scene.renderer.frame_stats().draw_calls == 2);
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("half-transparent sprites blend over the target") {
    SpriteScene scene;
    cogs::render::Image image = scene.draw([](cogs::render::SpriteBatch &batch) {
        batch.draw(square(half_target, half_target, 32, {1.0, 1.0, 1.0, 0.5}, 0));
    });
    // premultiplied blending; straight-alpha blending would give a quarter
    cogs::test::check_pixel(image, 32, 32, {0.5, 0.5, 0.5, 1.0});
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("1,000 sprites over two textures on one layer take two draw calls") {
    SpriteScene scene;
    const std::array<std::uint8_t, 4> red_texel = {255, 0, 0, 255};
    const std::array<std::uint8_t, 4> blue_texel = {0, 0, 255, 255};
    cogs::render::Texture red_texture = cogs::render::Texture::create(scene.renderer, 1, 1);
    red_texture.write(red_texel.data(), red_texel.size());
    cogs::render::Texture blue_texture = cogs::render::Texture::create(scene.renderer, 1, 1);
    blue_texture.write(blue_texel.data(), blue_texel.size());
    cogs::render::Image image = scene.draw([&](cogs::render::SpriteBatch &batch) {
        for (int index = 0; index < 1000; ++index) {
            cogs::render::Sprite sprite =
                square(static_cast<float>(index % 32) * 2.0f + 1.0f,
                       static_cast<float>(index / 32) * 2.0f + 1.0f, 2, {1.0, 1.0, 1.0, 1.0}, 0);
            sprite.texture = index % 2 == 0 ? &red_texture : &blue_texture;
            batch.draw(sprite);
        }
    });
    CHECK(scene.renderer.frame_stats().draw_calls == 2);
    CHECK(scene.renderer.frame_stats().sprites == 1000);
    cogs::test::check_pixel(image, 1, 1, red);  // sprite 0
    cogs::test::check_pixel(image, 3, 1, blue); // sprite 1
    cogs::test::check_no_device_errors(scene.renderer);
}

TEST_CASE("each flush in a frame draws through its own camera, over the ones before it") {
    SpriteScene scene;
    cogs::render::Camera2D shifted = scene.camera;
    shifted.position = {half_target + 16.0f, half_target}; // the same world point, 16 pixels left
    REQUIRE(scene.renderer.begin_frame());
    scene.batch.draw(square(half_target, half_target, 8, red, 5));
    scene.batch.flush(scene.renderer.pass(), scene.camera);
    scene.batch.draw(square(half_target, half_target, 8, blue, 0));
    scene.batch.draw(square(half_target + 16.0f, half_target, 8, blue, 0));
    scene.batch.flush(scene.renderer.pass(), shifted);
    for (int index = 0; index < 100; ++index) { // more than the instance buffer has room for
        scene.batch.draw(square(static_cast<float>(index % 8) * 2.0f + 1.0f, 63.0f, 2, red, 0));
    }
    scene.batch.flush(scene.renderer.pass(), scene.camera);
    scene.renderer.end_frame();
    CHECK(scene.renderer.frame_stats().draw_calls == 3);
    CHECK(scene.renderer.frame_stats().sprites == 103);
    const cogs::render::Image image = scene.renderer.capture();
    cogs::test::check_pixel(image, 32, 32, blue); // the second flush's sprite moved onto the first
    cogs::test::check_pixel(image, 16, 32, blue);
    cogs::test::check_pixel(image, 1, 63, red);

    const cogs::render::Image next = scene.draw([](cogs::render::SpriteBatch &batch) {
        batch.draw(square(half_target, half_target, 8, red, 0));
    });
    cogs::test::check_pixel(next, 32, 32, red);
    cogs::test::check_pixel(next, 16, 32, clear_color);
    cogs::test::check_no_device_errors(scene.renderer);
}
