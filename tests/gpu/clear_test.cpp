#include "gpu_test_support.h"

#include <doctest/doctest.h>

#include <cstdint>

using cogs::test::target_size;

namespace {

void check_cleared_to(const cogs::render::Color &color) {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, color);
    cogs::render::Image image = cogs::test::draw_frame(renderer, [](cogs::render::RenderPass &) {});
    REQUIRE(image.width == target_size);
    REQUIRE(image.height == target_size);
    REQUIRE(image.pixels.size() == std::size_t{target_size} * target_size * 4);
    const std::uint32_t last = target_size - 1;
    cogs::test::check_pixel(image, target_size / 2, target_size / 2, color);
    cogs::test::check_pixel(image, 0, 0, color);
    cogs::test::check_pixel(image, last, 0, color);
    cogs::test::check_pixel(image, 0, last, color);
    cogs::test::check_pixel(image, last, last, color);
    cogs::test::check_no_device_errors(renderer);
}

} // namespace

TEST_CASE("an offscreen software frame reads back its clear colour") {
    check_cleared_to({0.25, 0.5, 0.75, 1.0});
}

TEST_CASE("a second clear colour reads back too, so the result is not a constant") {
    check_cleared_to({0.9, 0.1, 0.3, 0.6});
}

TEST_CASE("capture is empty before any frame is drawn") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, {});
    CHECK(renderer.capture().empty());
    cogs::test::check_no_device_errors(renderer);
}

TEST_CASE("resize changes the captured size, and a zero size skips frames") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, {});

    renderer.resize(32, 16);
    cogs::render::Image image = cogs::test::draw_frame(renderer, [](cogs::render::RenderPass &) {});
    CHECK(image.width == 32);
    CHECK(image.height == 16);
    CHECK(image.pixels.size() == std::size_t{32} * 16 * 4);

    renderer.resize(0, 0); // eg a minimised window
    CHECK_FALSE(renderer.begin_frame());
    CHECK(renderer.capture().empty());
    cogs::test::check_no_device_errors(renderer);
}
