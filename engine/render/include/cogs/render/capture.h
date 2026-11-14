#pragma once

#include <cstdint>
#include <vector>

namespace cogs::render {

// Tightly packed RGBA8 pixels, top row first.
struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels; // width * height * 4 bytes

    bool empty() const { return pixels.empty(); }
};

// Returns false, having logged why, when the image is empty or the file cannot be written.
bool write_png(const Image &image, const char *path);

} // namespace cogs::render
