#pragma once

// Shared by the GPU tests: an offscreen renderer on the software adapter, and pixel checks.

#include "cogs/render/renderer.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdlib>

namespace cogs::test {

constexpr std::uint32_t target_size = 64;
constexpr int channel_tolerance = 2;

inline int to_byte(double channel) { return static_cast<int>(channel * 255.0 + 0.5); }

// An offscreen target (a target_size square unless given) on the software adapter, Ready or the
// test stops.
inline void init_software_renderer(render::Renderer &renderer, const render::Color &clear_color,
                                   std::uint32_t width = target_size,
                                   std::uint32_t height = target_size) {
    render::RenderOptions options;
    options.software = true;
    options.clear_color = clear_color;
    REQUIRE(renderer.init_offscreen(width, height, options));
    REQUIRE(renderer.state() == render::RendererState::Ready);
}

// Draws one frame with draw(pass) and reads it back.
template <typename Draw> render::Image draw_frame(render::Renderer &renderer, Draw draw) {
    REQUIRE(renderer.begin_frame());
    draw(renderer.pass());
    renderer.end_frame();
    return renderer.capture();
}

// Every GPU test ends with this, so a WebGPU validation error fails the test that caused it.
inline void check_no_device_errors(const render::Renderer &renderer) {
    CHECK(renderer.error_count() == 0);
}

inline void check_pixel(const render::Image &image, std::uint32_t x, std::uint32_t y,
                        const render::Color &expected) {
    REQUIRE(x < image.width);
    REQUIRE(y < image.height);
    const std::uint8_t *pixel = &image.pixels[(std::size_t{y} * image.width + x) * 4];
    CAPTURE(x);
    CAPTURE(y);
    CHECK(std::abs(pixel[0] - to_byte(expected.r)) <= channel_tolerance);
    CHECK(std::abs(pixel[1] - to_byte(expected.g)) <= channel_tolerance);
    CHECK(std::abs(pixel[2] - to_byte(expected.b)) <= channel_tolerance);
    CHECK(std::abs(pixel[3] - to_byte(expected.a)) <= channel_tolerance);
}

} // namespace cogs::test
