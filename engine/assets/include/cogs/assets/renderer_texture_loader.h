#pragma once

#include "cogs/assets/assets.h"
#include "cogs/render/renderer.h"

namespace cogs::assets {

// The engine's texture loader: PNG through stb_image, uploaded as Rgba8Unorm through a Renderer,
// which must outlive it.
class RendererTextureLoader final : public TextureLoader {
  public:
    explicit RendererTextureLoader(const render::Renderer &renderer) : renderer_(renderer) {}

    bool decode(std::span<const std::uint8_t> file, DecodedImage &image,
                std::string &error) const override;
    bool can_upload() const override;
    bool upload(const DecodedImage &image, Texture &texture, std::string &error) override;

  private:
    const render::Renderer &renderer_;
};

} // namespace cogs::assets
