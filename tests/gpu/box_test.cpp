#include "sprite_test_support.h"

#include "cogs/render/sprite_batch.h"

#include <doctest/doctest.h>

#include <cstdint>

using cogs::render::Image;
using cogs::render::Sprite;
using cogs::render::SpriteBatch;
using cogs::render::SpriteShading;
using cogs::test::blue;
using cogs::test::check_no_device_errors;
using cogs::test::check_pixel;
using cogs::test::clear_color;
using cogs::test::half_target;
using cogs::test::red;
using cogs::test::SpriteScene;

namespace {

// Centred on the target, so a 48-wide box covers pixels 8 to 55.
Sprite box(float width, float height, float corner_radius) {
    Sprite sprite = cogs::test::square(half_target, half_target, 0, red, 0);
    sprite.size = {width, height};
    sprite.shading = SpriteShading::Box;
    sprite.corner_radius = corner_radius;
    return sprite;
}

int red_at(const Image &image, std::uint32_t x, std::uint32_t y) {
    return image.pixels[(std::size_t{y} * image.width + x) * 4];
}

Image draw_one(SpriteScene &scene, const Sprite &sprite) {
    return scene.draw([&sprite](SpriteBatch &batch) { batch.draw(sprite); });
}

} // namespace

TEST_CASE("a rounded box fills its middle and leaves its corners clear") {
    SpriteScene scene;
    const Image image = draw_one(scene, box(48, 48, 16));
    check_pixel(image, 32, 32, red);
    check_pixel(image, 8, 32, red); // the straight part of an edge stays sharp
    check_pixel(image, 7, 32, clear_color);
    for (const std::uint32_t x : {9u, 54u}) {
        for (const std::uint32_t y : {9u, 54u}) {
            check_pixel(image, x, y, clear_color);
        }
    }
    check_pixel(image, 14, 14, red); // just inside the arc, which crosses the diagonal at 12.7
    const int on_arc = red_at(image, 12, 12);
    CHECK(on_arc > 0); // anti-aliased
    CHECK(on_arc < 255);
    check_no_device_errors(scene.renderer);
}

TEST_CASE("a border is drawn inside the box, over its fill") {
    SpriteScene scene;
    Sprite bordered = box(48, 48, 0);
    bordered.border_width = 4;
    bordered.border_color = blue;
    const Image image = draw_one(scene, bordered);
    check_pixel(image, 7, 32, clear_color);
    check_pixel(image, 8, 32, blue);
    check_pixel(image, 11, 32, blue);
    check_pixel(image, 12, 32, red);
    check_pixel(image, 32, 55, blue);
    check_pixel(image, 8, 8, blue);
    check_no_device_errors(scene.renderer);
}

TEST_CASE("a box without a radius or border matches a plain quad") {
    SpriteScene scene;
    Sprite sprite = box(40, 24, 0);
    sprite.color = {1.0, 0.5, 0.25, 0.5};
    sprite.border_color = blue; // unused at zero width
    const Image box_image = draw_one(scene, sprite);
    sprite.shading = SpriteShading::Image;
    const Image quad_image = draw_one(scene, sprite);
    check_pixel(box_image, 32, 32, {0.5, 0.25, 0.125, 1.0}); // premultiplied over black
    CHECK(box_image.pixels == quad_image.pixels);
    check_no_device_errors(scene.renderer);
}

TEST_CASE("a corner radius stops at half the shorter side") {
    SpriteScene scene;
    const Image capsule = draw_one(scene, box(48, 16, 8));
    const Image clamped = draw_one(scene, box(48, 16, 100));
    CHECK(clamped.pixels == capsule.pixels);
    check_pixel(clamped, 32, 24, red);
    check_pixel(clamped, 8, 24, clear_color);
    check_no_device_errors(scene.renderer);
}

TEST_CASE("a box edge between pixels fades across both, at any zoom") {
    for (const float zoom : {1.0f, 4.0f}) {
        CAPTURE(zoom);
        SpriteScene scene;
        scene.camera.zoom = zoom;
        Sprite sprite = box(20.0f / zoom, 20.0f / zoom, 0);
        sprite.position.x += 0.25f / zoom; // the left edge is now at pixel 22.25
        const Image image = draw_one(scene, sprite);
        CHECK(red_at(image, 22, 32) == doctest::Approx(0.75 * 255).epsilon(0.02));
        CHECK(red_at(image, 42, 32) == doctest::Approx(0.25 * 255).epsilon(0.05));
        check_pixel(image, 21, 32, clear_color);
        check_pixel(image, 23, 32, red);
        check_no_device_errors(scene.renderer);
    }
}

TEST_CASE("a box of no size draws nothing") {
    SpriteScene scene;
    Sprite sprite = box(0, 0, 4);
    sprite.position = {half_target + 0.5f, half_target + 0.5f}; // on a pixel's centre
    check_pixel(draw_one(scene, sprite), 32, 32, clear_color);
    check_no_device_errors(scene.renderer);
}

TEST_CASE("boxes, quads and boxes above them draw in layer order from one flush") {
    SpriteScene scene;
    Sprite quad = cogs::test::square(half_target, half_target, 24, blue, 1);
    Sprite top = box(8, 8, 0);
    top.layer = 2;
    const Image image = scene.draw([&](SpriteBatch &batch) {
        batch.draw(top);
        batch.draw(quad);
        batch.draw(box(48, 48, 8));
    });
    check_pixel(image, 12, 32, red);
    check_pixel(image, 22, 32, blue);
    check_pixel(image, 32, 32, red);
    CHECK(scene.renderer.frame_stats().draw_calls == 3);
    check_no_device_errors(scene.renderer);
}
