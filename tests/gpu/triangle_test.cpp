#include "gpu_test_support.h"

#include "cogs/render/resources.h"
#include "shaders.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>

using cogs::test::target_size;

namespace {

constexpr cogs::render::Color clear_color = {0.1, 0.1, 0.1, 1.0};
constexpr cogs::render::Color triangle_color = {0.2, 0.8, 0.4, 1.0};

struct Vertex {
    float x;
    float y;
    float r;
    float g;
    float b;
    float a;
};
constexpr std::uint32_t vertex_stride = sizeof(Vertex);
constexpr std::uint32_t color_offset = 2 * sizeof(float);

// One colour at every vertex, so the centre pixel is that colour exactly. At the centre row the
// triangle spans clip x -0.25 to 0.25.
std::array<Vertex, 3> triangle_vertices() {
    auto vertex = [](float x, float y) {
        return Vertex{x,
                      y,
                      static_cast<float>(triangle_color.r),
                      static_cast<float>(triangle_color.g),
                      static_cast<float>(triangle_color.b),
                      static_cast<float>(triangle_color.a)};
    };
    return {vertex(-0.5f, -0.5f), vertex(0.5f, -0.5f), vertex(0.0f, 0.5f)};
}

// column-major, as WGSL's mat4x4f expects
std::array<float, 16> translation(float x, float y) {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, 0, 1};
}

// shaders/triangle.wgsl and everything it reads, drawn by draw()
struct TriangleScene {
    cogs::render::Shader shader;
    cogs::render::Pipeline pipeline;
    cogs::render::Buffer vertices;
    cogs::render::Buffer indices;
    cogs::render::Buffer camera;
    cogs::render::BindGroup camera_group;

    TriangleScene(const cogs::render::Renderer &renderer, float camera_x) {
        using namespace cogs::render;
        shader = Shader::create(renderer, cogs::shaders::triangle, "triangle");
        PipelineDesc desc;
        desc.shader = &shader;
        VertexBufferLayout layout;
        layout.stride = vertex_stride;
        layout.attributes = {{VertexFormat::Float32x2, 0, 0},
                             {VertexFormat::Float32x4, color_offset, 1}};
        desc.vertex_buffers = {layout};
        desc.bind_groups = {{{0, BindingType::UniformBuffer, Visibility::Vertex}}};
        desc.label = "triangle";
        pipeline = Pipeline::create(renderer, desc);

        std::array<Vertex, 3> vertex_data = triangle_vertices();
        vertices = Buffer::create(renderer, BufferUsage::Vertex, sizeof(vertex_data));
        vertices.write(vertex_data.data(), sizeof(vertex_data));
        std::array<std::uint16_t, 4> index_data = {0, 1, 2, 0}; // padded to 4-byte writes
        indices = Buffer::create(renderer, BufferUsage::Index, sizeof(index_data));
        indices.write(index_data.data(), sizeof(index_data));
        std::array<float, 16> view_projection = translation(camera_x, 0.0f);
        camera = Buffer::create(renderer, BufferUsage::Uniform, sizeof(view_projection));
        camera.write(view_projection.data(), sizeof(view_projection));
        camera_group = BindGroup::create(renderer, pipeline, 0, {{0, camera}});
        REQUIRE(pipeline.valid());
        REQUIRE(camera_group.valid());
    }

    void bind(cogs::render::RenderPass &pass) const {
        pass.set_pipeline(pipeline);
        pass.set_bind_group(0, camera_group);
        pass.set_vertex_buffer(0, vertices);
    }
};

std::uint32_t pixel_at_clip(float clip) {
    return static_cast<std::uint32_t>((clip + 1.0f) * 0.5f * static_cast<float>(target_size));
}

void check_centred_triangle(const cogs::render::Image &image) {
    const std::uint32_t last = target_size - 1;
    cogs::test::check_pixel(image, target_size / 2, target_size / 2, triangle_color);
    cogs::test::check_pixel(image, 0, 0, clear_color);
    cogs::test::check_pixel(image, last, 0, clear_color);
    cogs::test::check_pixel(image, 0, last, clear_color);
    cogs::test::check_pixel(image, last, last, clear_color);
}

} // namespace

TEST_CASE("a triangle drawn through the render interface covers the centre, not the corners") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    TriangleScene scene(renderer, 0.0f);
    cogs::render::Image image =
        cogs::test::draw_frame(renderer, [&](cogs::render::RenderPass &pass) {
            scene.bind(pass);
            pass.draw(3);
        });
    check_centred_triangle(image);
    cogs::test::check_no_device_errors(renderer);
}

TEST_CASE("an indexed draw gives the same triangle") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    TriangleScene scene(renderer, 0.0f);
    cogs::render::Image image =
        cogs::test::draw_frame(renderer, [&](cogs::render::RenderPass &pass) {
            scene.bind(pass);
            pass.set_index_buffer(scene.indices, cogs::render::IndexFormat::Uint16);
            pass.draw_indexed(3);
        });
    check_centred_triangle(image);
    cogs::test::check_no_device_errors(renderer);
}

TEST_CASE("the camera uniform moves the triangle") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    const float camera_x = 0.75f; // the centre row now spans clip x 0.5 to 1.0
    TriangleScene scene(renderer, camera_x);
    cogs::render::Image image =
        cogs::test::draw_frame(renderer, [&](cogs::render::RenderPass &pass) {
            scene.bind(pass);
            pass.draw(3);
        });
    cogs::test::check_pixel(image, target_size / 2, target_size / 2, clear_color);
    cogs::test::check_pixel(image, pixel_at_clip(camera_x), target_size / 2, triangle_color);
    cogs::test::check_no_device_errors(renderer);
}

TEST_CASE("a texture is sampled through a bind group") {
    using namespace cogs::render;
    // a full-screen triangle whose uv is 0,0 at the top left
    constexpr const char *textured_wgsl = R"(
@group(0) @binding(0) var image: texture_2d<f32>;
@group(0) @binding(1) var image_sampler: sampler;

struct VertexOutput {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
};

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> VertexOutput {
    let corner = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
    var output: VertexOutput;
    output.position = vec4f(corner * 2.0 - 1.0, 0.0, 1.0);
    output.uv = vec2f(corner.x, 1.0 - corner.y);
    return output;
}

@fragment
fn fs_main(input: VertexOutput) -> @location(0) vec4f {
    return textureSample(image, image_sampler, input.uv);
}
)";
    Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    Shader shader = Shader::create(renderer, textured_wgsl, "textured");
    PipelineDesc desc;
    desc.shader = &shader;
    desc.bind_groups = {{{0, BindingType::Texture, Visibility::Fragment},
                         {1, BindingType::Sampler, Visibility::Fragment}}};
    Pipeline pipeline = Pipeline::create(renderer, desc);

    // 2x2 texels, top row first: red, green / blue, white
    const std::array<std::uint8_t, 16> texels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    Texture texture = Texture::create(renderer, 2, 2);
    texture.write(texels.data(), texels.size());
    Sampler sampler = Sampler::create(renderer, Filter::Nearest);
    BindGroup group = BindGroup::create(renderer, pipeline, 0, {{0, texture}, {1, sampler}});
    REQUIRE(group.valid());

    Image image = cogs::test::draw_frame(renderer, [&](RenderPass &pass) {
        pass.set_pipeline(pipeline);
        pass.set_bind_group(0, group);
        pass.draw(3);
    });
    const std::uint32_t first_half = target_size / 4;
    const std::uint32_t second_half = target_size * 3 / 4;
    cogs::test::check_pixel(image, first_half, first_half, {1.0, 0.0, 0.0, 1.0});
    cogs::test::check_pixel(image, second_half, first_half, {0.0, 1.0, 0.0, 1.0});
    cogs::test::check_pixel(image, first_half, second_half, {0.0, 0.0, 1.0, 1.0});
    cogs::test::check_pixel(image, second_half, second_half, {1.0, 1.0, 1.0, 1.0});
    cogs::test::check_no_device_errors(renderer);
}

TEST_CASE("device errors are counted, so the zero checks above can fail") {
    cogs::render::Renderer renderer;
    cogs::test::init_software_renderer(renderer, clear_color);
    REQUIRE(renderer.error_count() == 0);

    cogs::render::Buffer buffer =
        cogs::render::Buffer::create(renderer, cogs::render::BufferUsage::Uniform, 16);
    const std::array<float, 8> too_much = {};
    buffer.write(too_much.data(), sizeof(too_much)); // 32 bytes into 16
    CHECK(renderer.error_count() == 1);

    cogs::render::Shader::create(renderer, "fn broken( {", "broken");
    CHECK(renderer.error_count() == 2);
}
