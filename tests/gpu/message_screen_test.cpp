#include "gpu_test_support.h"

#include "cogs/core/arena.h"
#include "cogs/render/message_screen.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>

namespace {

constexpr std::uint32_t width = 128;
constexpr std::uint32_t height = 64;
constexpr std::string_view lines[] = {"IT"};

bool light(const cogs::render::Image &image, std::uint32_t x, std::uint32_t y) {
    return image.pixels[(std::size_t{y} * image.width + x) * 4] > 128;
}

} // namespace

TEST_CASE("a message screen covers the frame and draws its letters in the middle") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, {1.0, 0.0, 0.0, 1.0}, width, height);
    cogs::FrameArena arena{64 * 1024};
    cogs::render::SpriteBatch batch{arena};
    REQUIRE(batch.create(renderer));
    const cogs::render::Image image =
        cogs::test::draw_frame(renderer, [&batch](cogs::render::RenderPass &pass) {
            cogs::render::draw_message_screen(
                batch, pass, {static_cast<float>(width), static_cast<float>(height)}, 2.0f, lines);
        });
    CHECK_FALSE(light(image, 0, 0)); // not the red the frame was cleared to
    CHECK_FALSE(light(image, width - 1, height - 1));
    // two letters of 6 by 2 pixels each, from (52, 18): the tops of I and T, and the gap by I's stem
    CHECK(light(image, 57, 19));
    CHECK(light(image, 65, 19));
    CHECK(light(image, 57, 25));
    CHECK_FALSE(light(image, 53, 25));
    cogs::test::check_no_device_errors(renderer);
}
