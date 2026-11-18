#include "guide_shots.h"

#include "shaders.h"

#include <array>
#include <cstdio>

namespace playground {

namespace {

constexpr cogs::render::Color clear_color = {0.13, 0.15, 0.2, 1.0};
constexpr cogs::render::Color label_color = {0.75, 0.78, 0.85, 1.0};
constexpr cogs::render::Color text_color = {1.0, 1.0, 1.0, 1.0};
constexpr float label_size = 22.0f;
constexpr float left_edge = -scene_size.x * 0.5f + 48.0f;

struct TriangleVertex {
    float x;
    float y;
    float r;
    float g;
    float b;
    float a;
};

// world units, y down, wound anticlockwise on screen like the GPU tests' triangle
constexpr std::array<TriangleVertex, 3> triangle_vertices = {{
    {0.0f, -220.0f, 0.9f, 0.25f, 0.2f, 1.0f},
    {-260.0f, 200.0f, 0.2f, 0.8f, 0.35f, 1.0f},
    {260.0f, 200.0f, 0.25f, 0.4f, 0.95f, 1.0f},
}};

constexpr float cog_sprite_size = 256.0f;
constexpr float cog_sprite_offset = 200.0f; // either side of the centre

constexpr std::string_view sample_text = "Sharp at any size";
constexpr float small_text_size = 16.0f;
constexpr float large_text_size = 96.0f;
constexpr float small_line_y = -296.0f;
constexpr float large_line_y = -216.0f;
constexpr float scaled_line_y = -10.0f;
constexpr float scaled_copy_margin = 16.0f; // screenshot tooling pastes a margin round the copy
constexpr float label_gap = 34.0f;          // from a label's top to the top of the line it names

} // namespace

std::unique_ptr<Scene> make_guide_shot_scene(std::string_view name, const SceneServices &services) {
    if (name == "clear") {
        return std::make_unique<ClearScene>(services);
    }
    if (name == "triangle") {
        return std::make_unique<TriangleScene>(services);
    }
    if (name == "placeholder") {
        return std::make_unique<PlaceholderScene>(services);
    }
    if (name == "text_sizes") {
        return std::make_unique<TextSizesScene>(services);
    }
    return nullptr;
}

GuideShotScene::GuideShotScene(const SceneServices &services)
    : services_(services), quit_action_(services.actions.find("quit")) {
    services_.renderer.set_clear_color(clear_color);
}

bool GuideShotScene::tick(const cogs::input::InputFrame &input, double tick_seconds) {
    static_cast<void>(tick_seconds);
    return !input.pressed(quit_action_);
}

cogs::render::Camera2D GuideShotScene::camera(std::uint32_t width, std::uint32_t height) const {
    return letterbox_camera(width, height);
}

bool TriangleScene::create_gpu() {
    using namespace cogs::render;
    gpu_tried_ = true;
    const Renderer &renderer = services_.renderer;
    shader_ = Shader::create(renderer, cogs::shaders::triangle, "guide triangle");
    PipelineDesc desc;
    desc.shader = &shader_;
    VertexBufferLayout layout;
    layout.stride = sizeof(TriangleVertex);
    layout.attributes = {{VertexFormat::Float32x2, 0, 0},
                         {VertexFormat::Float32x4, 2 * sizeof(float), 1}}; // after x, y
    desc.vertex_buffers = {layout};
    desc.bind_groups = {{{0, BindingType::UniformBuffer, Visibility::Vertex}}};
    desc.label = "guide triangle";
    pipeline_ = Pipeline::create(renderer, desc);
    vertices_ = Buffer::create(renderer, BufferUsage::Vertex, sizeof(triangle_vertices));
    vertices_.write(triangle_vertices.data(), sizeof(triangle_vertices));
    camera_ = Buffer::create(renderer, BufferUsage::Uniform, sizeof(Matrix4));
    camera_group_ = BindGroup::create(renderer, pipeline_, 0, {{0, camera_}});
    return camera_group_.valid();
}

void TriangleScene::encode(cogs::render::RenderPass &pass) {
    if (!gpu_tried_ && !create_gpu()) {
        std::printf("playground: triangle: could not create its pipeline\n");
    }
    if (!camera_group_.valid()) {
        return;
    }
    const cogs::render::Renderer &renderer = services_.renderer;
    const cogs::render::Matrix4 view_projection =
        camera(renderer.width(), renderer.height()).view_projection();
    camera_.write(view_projection.data(), sizeof(view_projection));
    pass.set_pipeline(pipeline_);
    pass.set_bind_group(0, camera_group_);
    pass.set_vertex_buffer(0, vertices_);
    pass.draw(static_cast<std::uint32_t>(triangle_vertices.size()));
}

LabelledScene::LabelledScene(const SceneServices &services)
    : GuideShotScene(services), text_(services.sprites) {
    using namespace cogs::literals;
    font_ = services_.assets.load<cogs::assets::Font>("fonts/inter"_asset,
                                                      cogs::assets::AssetScope::Scene);
}

bool LabelledScene::font_ready() {
    cogs::assets::Assets &assets = services_.assets;
    if (assets.state(font_) != cogs::assets::AssetState::Ready) {
        return false;
    }
    const cogs::assets::Font &font = assets.get(font_);
    text_.set_font(font.metrics, assets.get(font.atlas).gpu);
    return true;
}

PlaceholderScene::PlaceholderScene(const SceneServices &services) : LabelledScene(services) {
    using namespace cogs::literals;
    using cogs::assets::AssetScope;
    cog_ = services_.assets.load<cogs::assets::Texture>("sprites/cog"_asset, AssetScope::Scene);
    // no such file, so it fails and the placeholder stands in for good
    missing_ =
        services_.assets.load<cogs::assets::Texture>("sprites/missing"_asset, AssetScope::Scene);
}

void PlaceholderScene::draw(double alpha) {
    static_cast<void>(alpha);
    const std::array<cogs::assets::AssetHandle<cogs::assets::Texture>, 2> textures = {cog_,
                                                                                      missing_};
    const std::array<const char *, 2> labels = {"sprites/cog: loaded", "sprites/missing: failed"};
    const bool labelled = font_ready();
    for (std::size_t index = 0; index < textures.size(); ++index) {
        cogs::render::Sprite sprite;
        const float centre_x = index == 0 ? -cog_sprite_offset : cog_sprite_offset;
        sprite.position = {centre_x, 0.0f};
        sprite.size = {cog_sprite_size, cog_sprite_size};
        sprite.texture = &services_.assets.get(textures[index]).gpu;
        services_.sprites.draw(sprite);
        if (labelled) {
            text_.draw(labels[index],
                       {centre_x - cog_sprite_size * 0.5f, cog_sprite_size * 0.5f + 24.0f},
                       label_size, label_color);
        }
    }
}

void PlaceholderScene::print_report() const {
    const cogs::assets::Assets &assets = services_.assets;
    std::printf("playground: placeholder: sprites/cog %s, sprites/missing %s\n",
                assets.state(cog_) == cogs::assets::AssetState::Ready ? "ready" : "not ready",
                assets.state(missing_) == cogs::assets::AssetState::Failed ? "failed"
                                                                           : "not failed");
}

void TextSizesScene::draw(double alpha) {
    static_cast<void>(alpha);
    if (!font_ready()) {
        return;
    }
    char label[96];
    auto draw_label = [&](float line_y) {
        text_.draw(label, {left_edge, line_y - label_gap}, label_size, label_color);
    };
    std::snprintf(label, sizeof(label), "MSDF at %.0f px", static_cast<double>(small_text_size));
    draw_label(small_line_y);
    small_box_size_ =
        text_.draw(sample_text, {left_edge, small_line_y}, small_text_size, text_color);
    std::snprintf(label, sizeof(label), "MSDF at %.0f px", static_cast<double>(large_text_size));
    draw_label(large_line_y);
    text_.draw(sample_text, {left_edge, large_line_y}, large_text_size, text_color);
    std::snprintf(label, sizeof(label),
                  "The %.0f px line scaled up %.0fx, as a bitmap font would be",
                  static_cast<double>(small_text_size),
                  static_cast<double>(large_text_size / small_text_size));
    draw_label(scaled_line_y - scaled_copy_margin);
}

void TextSizesScene::print_report() const {
    const cogs::render::Renderer &renderer = services_.renderer;
    const cogs::render::Camera2D view = camera(renderer.width(), renderer.height());
    const cogs::render::Vec2 small_min = view.world_to_screen({left_edge, small_line_y});
    const cogs::render::Vec2 small_max =
        view.world_to_screen({left_edge + small_box_size_.x, small_line_y + small_box_size_.y});
    const cogs::render::Vec2 scaled_min = view.world_to_screen({left_edge, scaled_line_y});
    // screenshot tooling reads this line
    std::printf("playground: text_sizes small %.0f %.0f %.0f %.0f scaled %.0f %.0f %.0f\n",
                static_cast<double>(small_min.x), static_cast<double>(small_min.y),
                static_cast<double>(small_max.x - small_min.x),
                static_cast<double>(small_max.y - small_min.y), static_cast<double>(scaled_min.x),
                static_cast<double>(scaled_min.y),
                static_cast<double>(large_text_size / small_text_size));
}

} // namespace playground
