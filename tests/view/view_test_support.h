#pragma once

// Shared by the GPU-free tests of the view tree and of layout: a tree with assets that load for
// real, and checks.

#include "cogs/view/view_tree.h"

#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace cogs::test {

using namespace cogs::literals;
using cogs::render::Sprite;
using cogs::render::SpriteVector;
using cogs::view::BoxDrawable;
using cogs::view::DisplayMetrics;
using cogs::view::NodeHandle;
using cogs::view::SpriteDrawable;
using cogs::view::Vec2;
using cogs::view::ViewRoot;
using cogs::view::ViewTree;

// Decodes for real and uploads nowhere.
class CpuTextureLoader final : public cogs::assets::TextureLoader {
  public:
    bool decode(std::span<const std::uint8_t> file, cogs::assets::DecodedImage &image,
                std::string &error) const override {
        return cogs::assets::decode_png(file, image, error);
    }
    bool upload(const cogs::assets::DecodedImage &, cogs::assets::Texture &,
                std::string &) override {
        return true;
    }
};

struct ViewFixture {
    cogs::assets::Vfs vfs{{0}};
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    ViewTree tree;

    NodeHandle world() const { return tree.root(ViewRoot::World); }
    NodeHandle screen() const { return tree.root(ViewRoot::Screen); }

    NodeHandle sized_box(NodeHandle parent, Vec2 position, Vec2 size, const BoxDrawable &box = {}) {
        const NodeHandle node = tree.create(parent);
        tree.set_position(node, position);
        tree.set_size(node, size);
        tree.set_box(node, box);
        return node;
    }

    // the project's font, loaded before it returns
    cogs::assets::AssetHandle<cogs::assets::Font> font() {
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        const auto handle =
            assets.load<cogs::assets::Font>("fonts/inter"_asset, cogs::assets::AssetScope::Global);
        const std::uint64_t deadline = SDL_GetTicks() + 10000;
        while (assets.state(handle) != cogs::assets::AssetState::Ready &&
               SDL_GetTicks() < deadline) {
            assets.pump();
        }
        REQUIRE(assets.state(handle) == cogs::assets::AssetState::Ready);
        return handle;
    }

    // a node whose untextured sprite is tagged by its tint's red channel
    NodeHandle tagged(NodeHandle parent, int tag, std::int32_t layer = 0) {
        const NodeHandle node = tree.create(parent);
        SpriteDrawable sprite;
        sprite.size = {1.0f, 1.0f};
        sprite.tint = {tag / 100.0, 0.0, 0.0, 1.0};
        tree.set_sprite(node, sprite);
        tree.set_layer(node, layer);
        return node;
    }

    SpriteVector collect(ViewRoot which = ViewRoot::World) {
        SpriteVector sprites{cogs::StdAllocator<Sprite>(cogs::MemCategory::scenes)};
        tree.collect(which, assets, sprites);
        return sprites;
    }

    std::vector<int> tags(ViewRoot which = ViewRoot::World) {
        std::vector<int> result;
        for (const Sprite &sprite : collect(which)) {
            result.push_back(static_cast<int>(sprite.color.r * 100.0 + 0.5));
        }
        return result;
    }
};

inline DisplayMetrics metrics_at(Vec2 pixel_size, float display_scale, float ui_scale = 1.0f) {
    DisplayMetrics metrics;
    metrics.pixel_size = pixel_size;
    metrics.display_scale = display_scale;
    metrics.ui_scale = ui_scale;
    return metrics;
}

inline void check_vec(Vec2 actual, Vec2 expected) {
    CHECK(actual.x == doctest::Approx(expected.x).epsilon(1e-4));
    CHECK(actual.y == doctest::Approx(expected.y).epsilon(1e-4));
}

} // namespace cogs::test
