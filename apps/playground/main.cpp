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
        // squeeze x by the aspect ratio, column-major as WGSL's mat4x4f expects
        float x_scale = static_cast<float>(height) / static_cast<float>(width);
        const Matrix view_projection = {x_scale, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        camera_.write(view_projection.data(), sizeof(view_projection));
        pass.set_pipeline(pipeline_);
        pass.set_bind_group(0, camera_group_);
        pass.set_vertex_buffer(0, vertices_);
        pass.draw(3);
    }

  private:
    using Matrix = std::array<float, 16>;
    static constexpr std::uint32_t color_offset = 2 * sizeof(float);

    cogs::render::Shader shader_;
    cogs::render::Pipeline pipeline_;
    cogs::render::Buffer vertices_;
    cogs::render::Buffer camera_;
    cogs::render::BindGroup camera_group_;
};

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
        return renderer_.init(window(), options) ? cogs::AppResult::Continue
                                                 : cogs::AppResult::Failure;
    }

    cogs::AppResult event(const SDL_Event &event) override {
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            renderer_.resize(static_cast<std::uint32_t>(event.window.data1),
                             static_cast<std::uint32_t>(event.window.data2));
        }
        return App::event(event);
    }

    void tick() override { ++ticks_; }

    void render(double /*alpha*/) override {
        ++frames_;
        renderer_.set_clear_color(cycling_color(static_cast<double>(ticks_) * tick_seconds()));
        if (renderer_.begin_frame()) {
            if (!triangle_created_) {
                triangle_.create(
                    renderer_); // begin_frame() is true only once the renderer is Ready
                triangle_created_ = true;
            }
            triangle_.draw(renderer_.pass(), renderer_.width(), renderer_.height());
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
    Triangle triangle_;
    bool triangle_created_ = false;
    std::uint64_t ticks_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t frames_drawn_ = 0;
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
