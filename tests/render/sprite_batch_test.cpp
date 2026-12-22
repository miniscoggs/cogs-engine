// GPU-free: the order SpriteBatch draws in and the runs it groups, plus Camera2D's mapping. The
// textures are never created, so only their addresses matter.

#include "cogs/core/arena.h"
#include "cogs/render/sprite_batch.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

using cogs::FrameArena;
using cogs::render::Camera2D;
using cogs::render::Sprite;
using cogs::render::SpriteList;
using cogs::render::Texture;
using cogs::render::Vec2;

namespace {

constexpr std::size_t arena_bytes = 64 * 1024;

Sprite sprite_on(std::int32_t layer, const Texture *texture) {
    Sprite sprite;
    sprite.layer = layer;
    sprite.texture = texture;
    return sprite;
}

std::vector<std::uint32_t> draw_order(const SpriteList &list) {
    return {list.order().begin(), list.order().end()};
}

} // namespace

TEST_CASE("sprites sort by layer, then texture in first-added order, then submission") {
    FrameArena arena(arena_bytes);
    SpriteList list(arena);
    Texture texture_a;
    Texture texture_b;
    list.add(sprite_on(1, &texture_a));  // 0
    list.add(sprite_on(0, &texture_b));  // 1
    list.add(sprite_on(1, &texture_b));  // 2
    list.add(sprite_on(0, &texture_a));  // 3
    list.add(sprite_on(1, &texture_a));  // 4
    list.add(sprite_on(0, &texture_b));  // 5
    list.add(sprite_on(-2, &texture_b)); // 6
    list.sort();

    CHECK(draw_order(list) == std::vector<std::uint32_t>{6, 3, 1, 5, 0, 4, 2});
    const auto runs = list.runs();
    REQUIRE(runs.size() == 5);
    CHECK(runs[0].texture == &texture_b);
    CHECK(runs[0].count == 1);
    CHECK(runs[1].texture == &texture_a);
    CHECK(runs[1].first == 1);
    CHECK(runs[1].count == 1);
    CHECK(runs[2].texture == &texture_b);
    CHECK(runs[2].count == 2);
    CHECK(runs[3].texture == &texture_a);
    CHECK(runs[3].first == 4);
    CHECK(runs[3].count == 2);
    CHECK(runs[4].texture == &texture_b);
    CHECK(runs[4].first == 6);
    CHECK(runs[4].count == 1);
}

TEST_CASE("a run spans layers while the texture stays the same") {
    FrameArena arena(arena_bytes);
    SpriteList list(arena);
    Texture background;
    Texture cog;
    list.add(sprite_on(0, &background));
    for (std::int32_t index = 0; index < 50; ++index) {
        list.add(sprite_on(1 + index % 3, &cog));
    }
    list.sort();
    REQUIRE(list.runs().size() == 2);
    CHECK(list.runs()[0].texture == &background);
    CHECK(list.runs()[1].texture == &cog);
    CHECK(list.runs()[1].count == 50);
}

TEST_CASE("1,000 sprites over two textures on one layer make two runs") {
    FrameArena arena(arena_bytes);
    SpriteList list(arena);
    Texture texture_a;
    Texture texture_b;
    for (int index = 0; index < 1000; ++index) {
        list.add(sprite_on(0, index % 2 == 0 ? &texture_a : &texture_b));
    }
    list.sort();
    REQUIRE(list.runs().size() == 2);
    CHECK(list.runs()[0].count == 500);
    CHECK(list.runs()[1].count == 500);
    const auto order = list.order();
    REQUIRE(order.size() == 1000);
    CHECK(order[0] == 0);
    CHECK(order[1] == 2); // submission order within a run
    CHECK(order[500] == 1);
}

TEST_CASE("sprites without a texture form their own runs") {
    FrameArena arena(arena_bytes);
    SpriteList list(arena);
    Texture texture;
    list.add(sprite_on(0, nullptr));
    list.add(sprite_on(0, &texture));
    list.add(sprite_on(0, nullptr));
    list.sort();
    REQUIRE(list.runs().size() == 2);
    CHECK(list.runs()[0].texture == nullptr);
    CHECK(list.runs()[0].count == 2);
}

TEST_CASE("one texture through two shadings makes a run per shading, grouped like textures") {
    FrameArena arena(arena_bytes);
    SpriteList list(arena);
    Texture atlas;
    Sprite glyph = sprite_on(0, &atlas);
    glyph.shading = cogs::render::SpriteShading::Msdf;
    list.add(glyph);                // 0
    list.add(sprite_on(0, &atlas)); // 1
    list.add(glyph);                // 2
    list.sort();
    CHECK(draw_order(list) == std::vector<std::uint32_t>{0, 2, 1});
    REQUIRE(list.runs().size() == 2);
    CHECK(list.runs()[0].shading == cogs::render::SpriteShading::Msdf);
    CHECK(list.runs()[0].count == 2);
    CHECK(list.runs()[1].shading == cogs::render::SpriteShading::Image);
    CHECK(list.runs()[1].texture == &atlas);
}

TEST_CASE("boxes, glyphs and images mixed on one layer make a run each, and layers split them") {
    using cogs::render::SpriteShading;
    FrameArena arena(arena_bytes);
    SpriteList list(arena);
    Texture atlas;
    Sprite box = sprite_on(0, nullptr);
    box.shading = SpriteShading::Box;
    Sprite glyph = sprite_on(0, &atlas);
    glyph.shading = SpriteShading::Msdf;
    Sprite raised_box = box;
    raised_box.layer = 1;
    list.add(raised_box);            // 0
    list.add(box);                   // 1
    list.add(glyph);                 // 2
    list.add(sprite_on(0, nullptr)); // 3, a plain quad: a box's null texture, another shading
    list.add(box);                   // 4
    list.add(glyph);                 // 5
    list.sort();
    CHECK(draw_order(list) == std::vector<std::uint32_t>{1, 4, 2, 5, 3, 0});
    const auto runs = list.runs();
    REQUIRE(runs.size() == 4);
    CHECK(runs[0].shading == SpriteShading::Box);
    CHECK(runs[0].count == 2);
    CHECK(runs[1].shading == SpriteShading::Msdf);
    CHECK(runs[1].texture == &atlas);
    CHECK(runs[1].count == 2);
    CHECK(runs[2].shading == SpriteShading::Image);
    CHECK(runs[2].count == 1);
    CHECK(runs[3].shading == SpriteShading::Box);
    CHECK(runs[3].first == 5);
    CHECK(runs[3].count == 1);
}

TEST_CASE("a sprite list keeps its sprites and empties when its arena resets") {
    FrameArena arena(256); // small, so the list grows into the arena's fallback
    SpriteList list(arena);
    Texture texture;
    for (int index = 0; index < 300; ++index) {
        Sprite sprite = sprite_on(index, &texture);
        sprite.position = {static_cast<float>(index), 0.0f};
        list.add(sprite);
    }
    REQUIRE(list.size() == 300);
    CHECK(arena.fallback_count() > 0);
    CHECK(list.sprites()[299].position.x == doctest::Approx(299.0));
    list.sort();
    CHECK(list.order().size() == 300);

    arena.reset();
    CHECK(list.size() == 0);
    CHECK(list.order().empty());
    CHECK(list.runs().empty());
    list.add(sprite_on(0, &texture));
    CHECK(list.size() == 1);
    CHECK(list.order().empty()); // not sorted since the add
}

TEST_CASE("the camera maps the viewport to clip space and screen to world") {
    Camera2D camera;
    camera.position = {100.0f, 50.0f};
    camera.zoom = 2.0f;
    camera.viewport = {800.0f, 600.0f};
    const auto matrix = camera.view_projection();
    auto to_clip = [&matrix](Vec2 world) {
        return Vec2{matrix[0] * world.x + matrix[4] * world.y + matrix[12],
                    matrix[1] * world.x + matrix[5] * world.y + matrix[13]};
    };
    const Vec2 centre = to_clip(camera.position);
    CHECK(centre.x == doctest::Approx(0.0));
    CHECK(centre.y == doctest::Approx(0.0));
    // half the viewport over the zoom reaches the bottom right corner, where clip y is -1
    const Vec2 corner = to_clip({100.0f + 200.0f, 50.0f + 150.0f});
    CHECK(corner.x == doctest::Approx(1.0));
    CHECK(corner.y == doctest::Approx(-1.0));

    CHECK(camera.world_to_screen(camera.position).x == doctest::Approx(400.0));
    CHECK(camera.world_to_screen({300.0f, 200.0f}).y == doctest::Approx(600.0));
    const Vec2 world = camera.screen_to_world({10.0f, 20.0f});
    const Vec2 screen = camera.world_to_screen(world);
    CHECK(screen.x == doctest::Approx(10.0));
    CHECK(screen.y == doctest::Approx(20.0));
}
