#pragma once

// Shared by the GPU tests that draw through a SpriteBatch.

#include "gpu_test_support.h"

#include "cogs/core/arena.h"
#include "cogs/render/sprite_batch.h"

#include <doctest/doctest.h>

#include <cstdint>

namespace cogs::test {

constexpr render::Color clear_color = {0.0, 0.0, 0.0, 1.0};
constexpr render::Color red = {1.0, 0.0, 0.0, 1.0};
constexpr render::Color blue = {0.0, 0.0, 1.0, 1.0};
constexpr float half_target = target_size / 2.0f;

// A batch on a software renderer whose camera shows the target pixel for pixel, world 0,0 at the
// top left.
struct SpriteScene {
    render::Renderer renderer;
    FrameArena arena{64 * 1024};
    render::SpriteBatch batch{arena};
    render::Camera2D camera;

    SpriteScene() {
        init_software_renderer(renderer, clear_color);
        REQUIRE(batch.create(renderer));
        camera.position = {half_target, half_target};
        camera.viewport = {static_cast<float>(target_size), static_cast<float>(target_size)};
    }

    template <typename Submit> render::Image draw(Submit submit) {
        arena.reset();
        submit(batch);
        return draw_frame(renderer,
                          [this](render::RenderPass &pass) { batch.flush(pass, camera); });
    }
};

inline render::Sprite square(float x, float y, float size, const render::Color &color,
                             std::int32_t layer) {
    render::Sprite sprite;
    sprite.position = {x, y};
    sprite.size = {size, size};
    sprite.color = color;
    sprite.layer = layer;
    return sprite;
}

} // namespace cogs::test
