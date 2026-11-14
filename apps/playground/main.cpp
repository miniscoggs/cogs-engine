#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/assets/vfs.h"
#include "cogs/core/app_main.h"
#include "cogs/core/memory.h"
#include "cogs/core/version.h"
#include "cogs/render/render.h"
#include "cogs/render/renderer.h"
#include "cogs/render/resources.h"
#include "shaders.h"

#include <array>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

constexpr double clear_cycle_seconds = 6.0; // one trip round the colour wheel
constexpr double two_pi = 6.283185307179586;
constexpr double cog_turns_per_second = 0.25;
constexpr float cog_half_size = 0.3f; // in the camera's units, where the window is 2 tall

cogs::AppConfig playground_config() {
    cogs::AppConfig config;
    config.title = "Cogs playground";
    config.width = 1280;
    config.height = 720;
    config.tick_rate = 60;
    return config;
}

// tools/verify.py checks the core line's peak, which is SDL's own allocations
void print_memory_report() {
    cogs::MemoryStats stats = cogs::memory::stats();
    for (std::size_t index = 0; index < cogs::mem_category_count; ++index) {
        const cogs::CategoryStats &category = stats.categories[index];
        std::printf("playground: memory %-7s %10" PRIu64 " bytes now, %10" PRIu64 " peak (%" PRIu64
                    " allocations now, %" PRIu64 " peak)\n",
                    cogs::mem_category_name(static_cast<cogs::MemCategory>(index)),
                    category.current_bytes, category.peak_bytes, category.current_allocations,
                    category.peak_allocations);
    }
}

// A colour that moves round the hue wheel as the simulation ticks, so a frozen loop shows.
cogs::render::Color cycling_color(double seconds) {
    double phase = two_pi * seconds / clear_cycle_seconds;
    auto channel = [phase](double offset) { return 0.5 + 0.4 * std::sin(phase + offset); };
    return {channel(0.0), channel(two_pi / 3.0), channel(2.0 * two_pi / 3.0), 1.0};
}

using Matrix = std::array<float, 16>;

// squeezes x by the aspect ratio, so the window is 2 units tall at any size; column-major, as
// WGSL's mat4x4f expects
Matrix aspect_camera(std::uint32_t width, std::uint32_t height) {
    float x_scale = static_cast<float>(height) / static_cast<float>(width);
    return {x_scale, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

struct TriangleVertex {
    float x;
    float y;
    float r;
    float g;
    float b;
    float a;
};

// One coloured triangle through shaders/triangle.wgsl, its camera keeping it the same shape at
// any window size.
class Triangle {
  public:
    // needs a Ready renderer, which on web takes a few frames; a failure has been logged
    void create(const cogs::render::Renderer &renderer) {
        using namespace cogs::render;
        shader_ = Shader::create(renderer, cogs::shaders::triangle, "triangle");
        PipelineDesc desc;
        desc.shader = &shader_;
        VertexBufferLayout layout;
        layout.stride = sizeof(TriangleVertex);
        layout.attributes = {{VertexFormat::Float32x2, 0, 0},
                             {VertexFormat::Float32x4, color_offset, 1}};
        desc.vertex_buffers = {layout};
        desc.bind_groups = {{{0, BindingType::UniformBuffer, Visibility::Vertex}}};
        desc.label = "triangle";
        pipeline_ = Pipeline::create(renderer, desc);

        const std::array<TriangleVertex, 3> vertices = {{
            {-0.6f, -0.5f, 1.0f, 0.2f, 0.2f, 1.0f},
            {0.6f, -0.5f, 0.2f, 1.0f, 0.2f, 1.0f},
            {0.0f, 0.6f, 0.2f, 0.4f, 1.0f, 1.0f},
        }};
        vertices_ = Buffer::create(renderer, BufferUsage::Vertex, sizeof(vertices), "triangle");
        vertices_.write(vertices.data(), sizeof(vertices));
        camera_ = Buffer::create(renderer, BufferUsage::Uniform, sizeof(Matrix), "camera");
        camera_group_ = BindGroup::create(renderer, pipeline_, 0, {{0, camera_}});
    }

    void draw(cogs::render::RenderPass &pass, std::uint32_t width, std::uint32_t height) {
        if (!camera_group_.valid()) {
            return;
        }
        const Matrix view_projection = aspect_camera(width, height);
        camera_.write(view_projection.data(), sizeof(view_projection));
        pass.set_pipeline(pipeline_);
        pass.set_bind_group(0, camera_group_);
        pass.set_vertex_buffer(0, vertices_);
        pass.draw(3);
    }

  private:
    static constexpr std::uint32_t color_offset = 2 * sizeof(float);

    cogs::render::Shader shader_;
    cogs::render::Pipeline pipeline_;
    cogs::render::Buffer vertices_;
    cogs::render::Buffer camera_;
    cogs::render::BindGroup camera_group_;
};

struct QuadVertex {
    float x;
    float y;
    float u;
    float v;
};

// One texture asset on a spinning quad through shaders/textured_quad.wgsl, showing the
// placeholder until the asset is Ready.
class TexturedQuad {
  public:
    // needs a Ready renderer, as Triangle::create
    void create(const cogs::render::Renderer &renderer) {
        using namespace cogs::render;
        shader_ = Shader::create(renderer, cogs::shaders::textured_quad, "textured_quad");
        PipelineDesc desc;
        desc.shader = &shader_;
        VertexBufferLayout layout;
        layout.stride = sizeof(QuadVertex);
        layout.attributes = {{VertexFormat::Float32x2, 0, 0},
                             {VertexFormat::Float32x2, uv_offset, 1}};
        desc.vertex_buffers = {layout};
        desc.bind_groups = {{{0, BindingType::UniformBuffer, Visibility::Vertex}},
                            {{0, BindingType::Texture, Visibility::Fragment},
                             {1, BindingType::Sampler, Visibility::Fragment}}};
        desc.blend = BlendMode::Alpha;
        desc.label = "textured_quad";
        pipeline_ = Pipeline::create(renderer, desc);
        vertices_ = Buffer::create(renderer, BufferUsage::Vertex, sizeof(Corners), "quad");
        camera_ = Buffer::create(renderer, BufferUsage::Uniform, sizeof(Matrix), "quad camera");
        camera_group_ = BindGroup::create(renderer, pipeline_, 0, {{0, camera_}});
        sampler_ = Sampler::create(renderer, Filter::Linear);
    }

    void draw(const cogs::render::Renderer &renderer, cogs::render::RenderPass &pass,
              const cogs::assets::Assets &assets,
              cogs::assets::AssetHandle<cogs::assets::Texture> texture, double turns) {
        cogs::assets::AssetState state = assets.state(texture);
        if (!texture_group_.valid() || state != bound_state_) {
            // the Ready texture replaces the placeholder, which itself arrives with the renderer
            const cogs::render::Texture &gpu_texture = assets.get(texture).gpu;
            texture_group_ = gpu_texture.valid()
                                 ? cogs::render::BindGroup::create(
                                       renderer, pipeline_, 1, {{0, gpu_texture}, {1, sampler_}})
                                 : cogs::render::BindGroup();
            bound_state_ = state;
        }
        if (!camera_group_.valid() || !texture_group_.valid()) {
            return;
        }
        const Corners corners = spun_corners(turns);
        vertices_.write(corners.data(), sizeof(corners));
        const Matrix view_projection = aspect_camera(renderer.width(), renderer.height());
        camera_.write(view_projection.data(), sizeof(view_projection));
        pass.set_pipeline(pipeline_);
        pass.set_bind_group(0, camera_group_);
        pass.set_bind_group(1, texture_group_);
        pass.set_vertex_buffer(0, vertices_);
        pass.draw(static_cast<std::uint32_t>(corners.size()));
    }

  private:
    using Corners = std::array<QuadVertex, 6>; // two triangles
    static constexpr std::uint32_t uv_offset = 2 * sizeof(float);

    static Corners spun_corners(double turns) {
        const float cosine = static_cast<float>(std::cos(two_pi * turns)) * cog_half_size;
        const float sine = static_cast<float>(std::sin(two_pi * turns)) * cog_half_size;
        auto corner = [cosine, sine](float x, float y, float u, float v) {
            return QuadVertex{x * cosine - y * sine, x * sine + y * cosine, u, v};
        };
        const QuadVertex top_left = corner(-1, 1, 0, 0);
        const QuadVertex top_right = corner(1, 1, 1, 0);
        const QuadVertex bottom_left = corner(-1, -1, 0, 1);
        const QuadVertex bottom_right = corner(1, -1, 1, 1);
        return {top_left, top_right, bottom_right, top_left, bottom_right, bottom_left};
    }

    cogs::render::Shader shader_;
    cogs::render::Pipeline pipeline_;
    cogs::render::Buffer vertices_;
    cogs::render::Buffer camera_;
    cogs::render::BindGroup camera_group_;
    cogs::render::Sampler sampler_;
    cogs::render::BindGroup texture_group_;
    cogs::assets::AssetState bound_state_ = cogs::assets::AssetState::Unloaded;
};

const char *asset_state_name(cogs::assets::AssetState state) {
    switch (state) {
    case cogs::assets::AssetState::Loading:
        return "loading";
    case cogs::assets::AssetState::Ready:
        return "ready";
    case cogs::assets::AssetState::Failed:
        return "failed";
    case cogs::assets::AssetState::Unloaded:
        break;
    }
    return "unloaded";
}

class PlaygroundApp : public cogs::App {
  public:
    PlaygroundApp() : App(playground_config()) {}

    cogs::AppResult init() override {
        std::printf("Cogs playground %s (%s)\n", cogs::version(), cogs::render::backend_name());
        const cogs::CommandLine &command_line = config().command_line;
        cogs::render::RenderOptions options;
        options.software = command_line.software;
        options.capture = !command_line.capture_path.empty();
        options.clear_color = cycling_color(0.0);
        if (!renderer_.init(window(), options) || !vfs_.mount(COGS_PLAYGROUND_ASSETS_DIR)) {
            return cogs::AppResult::Failure;
        }
        using namespace cogs::literals;
        cog_ = assets_.load<cogs::assets::Texture>("sprites/cog"_asset,
                                                   cogs::assets::AssetScope::Global);
        return cogs::AppResult::Continue;
    }

    cogs::AppResult event(const SDL_Event &event) override {
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            renderer_.resize(static_cast<std::uint32_t>(event.window.data1),
                             static_cast<std::uint32_t>(event.window.data2));
        }
        return App::event(event);
    }

    void tick() override { ++ticks_; }

    void render(double alpha) override {
        ++frames_;
        assets_.pump();
        renderer_.set_clear_color(cycling_color(static_cast<double>(ticks_) * tick_seconds()));
        if (renderer_.begin_frame()) {
            if (!scene_created_) { // begin_frame() is true only once the renderer is Ready
                triangle_.create(renderer_);
                cog_quad_.create(renderer_);
                scene_created_ = true;
            }
            triangle_.draw(renderer_.pass(), renderer_.width(), renderer_.height());
            double seconds = (static_cast<double>(ticks_) + alpha) * tick_seconds();
            cog_quad_.draw(renderer_, renderer_.pass(), assets_, cog_,
                           seconds * cog_turns_per_second);
            renderer_.end_frame();
            ++frames_drawn_;
        }
    }

    void quit() override {
        const std::string &capture_path = config().command_line.capture_path;
        if (!capture_path.empty() &&
            cogs::render::write_png(renderer_.capture(), capture_path.c_str())) {
            std::printf("playground: wrote %s\n", capture_path.c_str());
        }
        if (renderer_.error_count() != 0) {
            // tools/verify.py fails a smoke run that prints "WebGPU errors"
            std::printf("playground: %" PRIu64 " WebGPU errors\n", renderer_.error_count());
        }
        // tools/verify.py expects "texture sprites/cog ready"
        cogs::assets::AssetState cog_state = assets_.state(cog_);
        std::printf("playground: texture sprites/cog %s %ux%u\n", asset_state_name(cog_state),
                    assets_.get(cog_).width, assets_.get(cog_).height);
        assets_.release_scope(cogs::assets::AssetScope::Global);
        renderer_.shutdown(); // before the host destroys the window
        double elapsed_seconds =
            static_cast<double>(clock().elapsed_ns()) / cogs::nanoseconds_per_second;
        std::printf("playground: %" PRIu64 " ticks, %" PRIu64 " frames (%" PRIu64
                    " drawn) in %.3f s\n",
                    ticks_, frames_, frames_drawn_, elapsed_seconds);
        print_memory_report(); // before the host frees the window and SDL quits
    }

  private:
    cogs::render::Renderer renderer_;
    cogs::assets::Vfs vfs_;
    cogs::assets::RendererTextureLoader texture_loader_{renderer_};
    cogs::assets::Assets assets_{vfs_, texture_loader_};
    cogs::assets::AssetHandle<cogs::assets::Texture> cog_;
    Triangle triangle_;
    TexturedQuad cog_quad_;
    bool scene_created_ = false;
    std::uint64_t ticks_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t frames_drawn_ = 0;
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
