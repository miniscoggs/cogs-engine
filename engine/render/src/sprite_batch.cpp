#include "cogs/render/sprite_batch.h"

#include "native.h"
#include "shaders.h"

#include <SDL3/SDL_log.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace cogs::render {

namespace {

// One sprite as shaders/sprite.wgsl reads it, a per-instance vertex.
struct SpriteInstance {
    float center[2];
    float size[2];
    float rotation[2]; // cosine, sine
    float uv_rect[4];
    std::uint8_t color[4]; // premultiplied, Unorm8x4
    float distance_range;  // texels; text.wgsl only
};
static_assert(sizeof(SpriteInstance) == 48, "the vertex layout below assumes no padding");

constexpr std::uint64_t min_instance_capacity = 64;

std::uint8_t unorm8(double channel) {
    return static_cast<std::uint8_t>(std::clamp(channel, 0.0, 1.0) * 255.0 + 0.5);
}

SpriteInstance to_instance(const Sprite &sprite) {
    const Color &color = sprite.color;
    return {{sprite.position.x, sprite.position.y},
            {sprite.size.x, sprite.size.y},
            {std::cos(sprite.rotation), std::sin(sprite.rotation)},
            {sprite.uv.u0, sprite.uv.v0, sprite.uv.u1, sprite.uv.v1},
            {unorm8(color.r * color.a), unorm8(color.g * color.a), unorm8(color.b * color.a),
             unorm8(color.a)},
            sprite.distance_range};
}

VertexBufferLayout instance_layout() {
    VertexBufferLayout layout;
    layout.stride = sizeof(SpriteInstance);
    layout.per_instance = true;
    layout.attributes = {{VertexFormat::Float32x2, offsetof(SpriteInstance, center), 0},
                         {VertexFormat::Float32x2, offsetof(SpriteInstance, size), 1},
                         {VertexFormat::Float32x2, offsetof(SpriteInstance, rotation), 2},
                         {VertexFormat::Float32x4, offsetof(SpriteInstance, uv_rect), 3},
                         {VertexFormat::Unorm8x4, offsetof(SpriteInstance, color), 4},
                         {VertexFormat::Float32, offsetof(SpriteInstance, distance_range), 5}};
    return layout;
}

} // namespace

bool SpriteBatch::create_pipeline(SpriteShading shading, std::string_view wgsl,
                                  std::string_view label) {
    ShadingPipeline &shading_pipeline = pipeline(shading);
    shading_pipeline.shader = Shader::create(*renderer_, wgsl, label);
    PipelineDesc desc;
    desc.shader = &shading_pipeline.shader;
    desc.vertex_buffers = {instance_layout()};
    desc.bind_groups = {{{0, BindingType::UniformBuffer, Visibility::Vertex}},
                        {{0, BindingType::Texture, Visibility::Fragment},
                         {1, BindingType::Sampler, Visibility::Fragment}}};
    desc.blend = BlendMode::Premultiplied;
    desc.label = label;
    shading_pipeline.pipeline = Pipeline::create(*renderer_, desc);
    shading_pipeline.camera_group =
        BindGroup::create(*renderer_, shading_pipeline.pipeline, 0, {{0, camera_}});
    return shading_pipeline.camera_group.valid();
}

bool SpriteBatch::create(const Renderer &renderer) {
    renderer_ = &renderer; // for create_pipeline; cleared again on failure
    camera_ = Buffer::create(renderer, BufferUsage::Uniform, sizeof(Matrix4), "sprite camera");
    const bool pipelines_made =
        create_pipeline(SpriteShading::Image, cogs::shaders::sprite, "sprite") &&
        create_pipeline(SpriteShading::Msdf, cogs::shaders::text, "text");
    sampler_ = Sampler::create(renderer, Filter::Linear);
    white_ = Texture::create(renderer, 1, 1, TextureFormat::Rgba8Unorm, "sprite white");
    const std::uint8_t white_texel[4] = {255, 255, 255, 255};
    white_.write(white_texel, sizeof(white_texel));
    instances_ = Buffer();
    bind_groups_.clear();
    flushed_frame_ = 0;
    if (!pipelines_made || !sampler_.valid() || !white_.valid()) {
        SDL_Log("cogs: sprites: could not create the sprite batch");
        renderer_ = nullptr;
        return false;
    }
    return true;
}

bool SpriteBatch::reserve_instances(std::size_t count) {
    const std::uint64_t needed = std::uint64_t{count} * sizeof(SpriteInstance);
    if (instances_.valid() && instances_.size() >= needed) {
        return true;
    }
    std::uint64_t capacity = min_instance_capacity;
    while (capacity < count) {
        capacity *= 2;
    }
    instances_ = Buffer::create(*renderer_, BufferUsage::Vertex, capacity * sizeof(SpriteInstance),
                                "sprite instances");
    return instances_.valid();
}

const BindGroup *SpriteBatch::texture_bind_group(const Texture &texture, SpriteShading shading,
                                                 std::uint64_t frame) {
    const std::uint64_t serial = NativeAccess::impl(texture)->serial;
    auto cached = std::find_if(
        bind_groups_.begin(), bind_groups_.end(), [serial, shading](const CachedBindGroup &entry) {
            return entry.texture_serial == serial && entry.shading == shading;
        });
    if (cached == bind_groups_.end()) {
        BindGroup bind_group = BindGroup::create(*renderer_, pipeline(shading).pipeline, 1,
                                                 {{0, texture}, {1, sampler_}});
        if (!bind_group.valid()) {
            return nullptr;
        }
        bind_groups_.push_back({serial, shading, std::move(bind_group), frame});
        return &bind_groups_.back().bind_group;
    }
    cached->used_frame = frame;
    return &cached->bind_group;
}

void SpriteBatch::flush(RenderPass &pass, const Camera2D &camera) {
    auto *frame = NativeAccess::impl(pass);
    if (!valid() || frame == nullptr || frame->encoder == nullptr) {
        list_.clear();
        return;
    }
    if (frame->frame == flushed_frame_) {
        SDL_Log("cogs: sprites: dropped a second flush in one frame");
        list_.clear();
        return;
    }
    flushed_frame_ = frame->frame;

    list_.sort();
    std::span<const std::uint32_t> order = list_.order();
    std::span<const Sprite> sprites = list_.sprites();
    auto *instances = list_.arena().allocate_array<SpriteInstance>(order.size());
    if (!order.empty() && (instances == nullptr || !reserve_instances(order.size()))) {
        SDL_Log("cogs: sprites: out of memory, drew nothing this frame");
        list_.clear();
        return;
    }
    for (std::size_t position = 0; position < order.size(); ++position) {
        instances[position] = to_instance(sprites[order[position]]);
    }
    if (!order.empty()) {
        const Matrix4 view_projection = camera.view_projection();
        camera_.write(view_projection.data(), sizeof(view_projection));
        instances_.write(instances, order.size() * sizeof(SpriteInstance));
        pass.set_vertex_buffer(0, instances_);
    }
    const ShadingPipeline *bound = nullptr;
    for (const SpriteRun &run : list_.runs()) {
        const bool textured = run.texture != nullptr && run.texture->valid();
        const BindGroup *bind_group =
            texture_bind_group(textured ? *run.texture : white_, run.shading, flushed_frame_);
        if (bind_group == nullptr) {
            continue;
        }
        if (bound != &pipeline(run.shading)) {
            bound = &pipeline(run.shading);
            pass.set_pipeline(bound->pipeline);
            pass.set_bind_group(0, bound->camera_group);
        }
        pass.set_bind_group(1, *bind_group);
        pass.draw(6, run.count, 0, run.first); // first_instance indexes the instance buffer
        frame->stats.sprites += run.count;
    }
    // a texture not drawn this frame may be gone by the next, and its bind group would hold it
    std::erase_if(bind_groups_, [this](const CachedBindGroup &entry) {
        return entry.used_frame != flushed_frame_;
    });
    list_.clear();
}

} // namespace cogs::render
