#include "cogs/render/renderer.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdlib>

namespace {

constexpr std::uint32_t target_size = 64;
constexpr int channel_tolerance = 2;

struct Rgba {
    int r;
    int g;
    int b;
    int a;
};

int to_byte(double channel) { return static_cast<int>(channel * 255.0 + 0.5); }

// Clears an offscreen software target once and reads it back.
cogs::render::Image clear_and_capture(const cogs::render::Color &color) {
    cogs::render::RenderOptions options;
    options.software = true;
    options.clear_color = color;
    cogs::render::Renderer renderer;
    REQUIRE(renderer.init_offscreen(target_size, target_size, options));
    REQUIRE(renderer.state() == cogs::render::RendererState::Ready);
    REQUIRE(renderer.begin_frame());
    renderer.end_frame();
    return renderer.capture();
}

void check_pixel(const cogs::render::Image &image, std::uint32_t x, std::uint32_t y,
                 const cogs::render::Color &expected) {
    const std::uint8_t *pixel = &image.pixels[(std::size_t{y} * image.width + x) * 4];
    Rgba actual = {pixel[0], pixel[1], pixel[2], pixel[3]};
    CAPTURE(x);
    CAPTURE(y);
    CHECK(std::abs(actual.r - to_byte(expected.r)) <= channel_tolerance);
    CHECK(std::abs(actual.g - to_byte(expected.g)) <= channel_tolerance);
    CHECK(std::abs(actual.b - to_byte(expected.b)) <= channel_tolerance);
    CHECK(std::abs(actual.a - to_byte(expected.a)) <= channel_tolerance);
}

void check_cleared_to(const cogs::render::Color &color) {
    cogs::render::Image image = clear_and_capture(color);
    REQUIRE(image.width == target_size);
    REQUIRE(image.height == target_size);
    REQUIRE(image.pixels.size() == std::size_t{target_size} * target_size * 4);
    const std::uint32_t last = target_size - 1;
    check_pixel(image, target_size / 2, target_size / 2, color);
    check_pixel(image, 0, 0, color);
    check_pixel(image, last, 0, color);
    check_pixel(image, 0, last, color);
    check_pixel(image, last, last, color);
}

} // namespace

TEST_CASE("an offscreen software frame reads back its clear colour") {
    check_cleared_to({0.25, 0.5, 0.75, 1.0});
}

TEST_CASE("a second clear colour reads back too, so the result is not a constant") {
    check_cleared_to({0.9, 0.1, 0.3, 0.6});
}

TEST_CASE("capture is empty before any frame is drawn") {
    cogs::render::RenderOptions options;
    options.software = true;
    cogs::render::Renderer renderer;
    REQUIRE(renderer.init_offscreen(target_size, target_size, options));
    CHECK(renderer.capture().empty());
}

TEST_CASE("resize changes the captured size, and a zero size skips frames") {
    cogs::render::RenderOptions options;
    options.software = true;
    cogs::render::Renderer renderer;
    REQUIRE(renderer.init_offscreen(target_size, target_size, options));

    renderer.resize(32, 16);
    REQUIRE(renderer.begin_frame());
    renderer.end_frame();
    cogs::render::Image image = renderer.capture();
    CHECK(image.width == 32);
    CHECK(image.height == 16);
    CHECK(image.pixels.size() == std::size_t{32} * 16 * 4);

    renderer.resize(0, 0); // eg a minimised window
    CHECK_FALSE(renderer.begin_frame());
    CHECK(renderer.capture().empty());
}
