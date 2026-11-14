#include "gpu_test_support.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/render/resources.h"
#include "shaders.h"

#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>

using namespace cogs::literals;
using cogs::test::target_size;

namespace {

constexpr cogs::render::Color clear_color = {0.1, 0.1, 0.1, 1.0};
constexpr cogs::render::Color magenta = {1.0, 0.0, 1.0, 1.0};
constexpr cogs::render::Color black = {0.0, 0.0, 0.0, 1.0};
constexpr std::uint64_t pump_timeout_ms = 10000;

// The assets of the project, loaded through the engine's own texture loader on `renderer`.
struct LoadedAssets {
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader;
    cogs::assets::Assets assets;

    explicit LoadedAssets(const cogs::render::Renderer &renderer)
        : loader(renderer), assets(vfs, loader) {
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
    }

    void pump_until_loaded() {
        std::uint64_t deadline = SDL_GetTicks() + pump_timeout_ms;
        assets.pump();
        while (assets.loading_count() > 0 && SDL_GetTicks() < deadline) {
            SDL_Delay(1);
            assets.pump();
        }
        REQUIRE(assets.loading_count() == 0);
    }
};

// shaders/textured_quad.wgsl drawing one texture over the whole target, uv 0,0 at the top left
struct FullTargetQuad {
    cogs::render::Shader shader;
    cogs::render::Pipeline pipeline;
    cogs::render::Buffer vertices;
    cogs::render::Buffer camera;
    cogs::render::BindGroup camera_group;
    cogs::render::Sampler sampler;
    cogs::render::BindGroup texture_group;

    FullTargetQuad(const cogs::render::Renderer &renderer, const cogs::render::Texture &texture) {
        using namespace cogs::render;
        shader = Shader::create(renderer, cogs::shaders::textured_quad, "textured_quad");
        PipelineDesc desc;
        desc.shader = &shader;
        VertexBufferLayout layout;
        layout.stride = 4 * sizeof(float);
        layout.attributes = {{VertexFormat::Float32x2, 0, 0},
                             {VertexFormat::Float32x2, 2 * sizeof(float), 1}};
        desc.vertex_buffers = {layout};
        desc.bind_groups = {{{0, BindingType::UniformBuffer, Visibility::Vertex}},
                            {{0, BindingType::Texture, Visibility::Fragment},
                             {1, BindingType::Sampler, Visibility::Fragment}}};
        desc.blend = BlendMode::Alpha;
        pipeline = Pipeline::create(renderer, desc);

        const std::array<float, 24> corners = {-1, 1, 0, 0, 1, 1,  1, 0, 1,  -1, 1, 1,
                                               -1, 1, 0, 0, 1, -1, 1, 1, -1, -1, 0, 1};
        vertices = Buffer::create(renderer, BufferUsage::Vertex, sizeof(corners));
        vertices.write(corners.data(), sizeof(corners));
        const std::array<float, 16> identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        camera = Buffer::create(renderer, BufferUsage::Uniform, sizeof(identity));
        camera.write(identity.data(), sizeof(identity));
        camera_group = BindGroup::create(renderer, pipeline, 0, {{0, camera}});
        sampler = Sampler::create(renderer, Filter::Nearest);
        texture_group = BindGroup::create(renderer, pipeline, 1, {{0, texture}, {1, sampler}});
        REQUIRE(camera_group.valid());
        REQUIRE(texture_group.valid());
    }

    cogs::render::Image draw(cogs::render::Renderer &renderer) const {
        return cogs::test::draw_frame(renderer, [this](cogs::render::RenderPass &pass) {
            pass.set_pipeline(pipeline);
            pass.set_bind_group(0, camera_group);
            pass.set_bind_group(1, texture_group);
            pass.set_vertex_buffer(0, vertices);
            pass.draw(6);
        });
    }
};

// the centre of each quarter of the target: top left, top right, bottom left, bottom right
constexpr std::uint32_t near_quarter = target_size / 4;
constexpr std::uint32_t far_quarter = target_size * 3 / 4;

} // namespace

TEST_CASE("a loaded PNG drawn over the whole target reads back each quadrant's colour") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    LoadedAssets loaded(renderer);
    auto handle = loaded.assets.load<cogs::assets::Texture>("sprites/quadrants"_asset,
                                                            cogs::assets::AssetScope::Scene);
    loaded.pump_until_loaded();
    REQUIRE(loaded.assets.state(handle) == cogs::assets::AssetState::Ready);
    const cogs::assets::Texture &texture = loaded.assets.get(handle);
    CHECK(texture.width == 64);
    CHECK(texture.height == 64);
    REQUIRE(texture.gpu.valid());

    cogs::render::Image image = FullTargetQuad(renderer, texture.gpu).draw(renderer);
    cogs::test::check_pixel(image, near_quarter, near_quarter, {1.0, 0.0, 0.0, 1.0});
    cogs::test::check_pixel(image, far_quarter, near_quarter, {0.0, 1.0, 0.0, 1.0});
    cogs::test::check_pixel(image, near_quarter, far_quarter, {0.0, 0.0, 1.0, 1.0});
    cogs::test::check_pixel(image, far_quarter, far_quarter, {1.0, 1.0, 1.0, 1.0});
    cogs::test::check_no_device_errors(renderer);
}

TEST_CASE("a missing asset draws the magenta checker placeholder") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    LoadedAssets loaded(renderer);
    auto handle = loaded.assets.load<cogs::assets::Texture>("sprites/missing"_asset,
                                                            cogs::assets::AssetScope::Scene);
    loaded.pump_until_loaded();
    REQUIRE(loaded.assets.state(handle) == cogs::assets::AssetState::Failed);
    const cogs::assets::Texture &texture = loaded.assets.get(handle);
    REQUIRE(texture.gpu.valid());

    cogs::render::Image image = FullTargetQuad(renderer, texture.gpu).draw(renderer);
    cogs::test::check_pixel(image, near_quarter, near_quarter, magenta);
    cogs::test::check_pixel(image, far_quarter, near_quarter, black);
    cogs::test::check_pixel(image, near_quarter, far_quarter, black);
    cogs::test::check_pixel(image, far_quarter, far_quarter, magenta);
    cogs::test::check_no_device_errors(renderer);
}
