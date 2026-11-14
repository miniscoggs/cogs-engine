#include "cogs/render/capture.h"

#include <SDL3/SDL_log.h>

#include <stb_image_write.h>

namespace cogs::render {

bool write_png(const Image &image, const char *path) {
    if (image.empty()) {
        SDL_Log("cogs: nothing to write to %s, the image is empty", path);
        return false;
    }
    const int channels = 4;
    int row_bytes = static_cast<int>(image.width) * channels;
    if (stbi_write_png(path, static_cast<int>(image.width), static_cast<int>(image.height),
                       channels, image.pixels.data(), row_bytes) == 0) {
        SDL_Log("cogs: could not write %s", path);
        return false;
    }
    return true;
}

} // namespace cogs::render
