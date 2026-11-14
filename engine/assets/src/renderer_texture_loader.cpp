#include "cogs/assets/renderer_texture_loader.h"

namespace cogs::assets {

bool RendererTextureLoader::decode(std::span<const std::uint8_t> file, DecodedImage &image,
                                   std::string &error) const {
    return decode_png(file, image, error);
}

bool RendererTextureLoader::can_upload() const {
    return renderer_.state() == render::RendererState::Ready;
}

bool RendererTextureLoader::upload(const DecodedImage &image, Texture &texture,
                                   std::string &error) {
    // Rgba8Unorm, as the frame target is not sRGB, so texels reach it unchanged
    texture.gpu = render::Texture::create(renderer_, image.width, image.height,
                                          render::TextureFormat::Rgba8Unorm, "asset");
    if (!texture.gpu.valid()) {
        error = "the renderer could not create the texture";
        return false;
    }
    texture.gpu.write(image.pixels.data(), image.pixels.size());
    texture.width = image.width;
    texture.height = image.height;
    return true;
}

} // namespace cogs::assets
