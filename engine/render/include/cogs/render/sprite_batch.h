#pragma once

#include "cogs/core/arena.h"
#include "cogs/render/render_pass.h"
#include "cogs/render/renderer.h"
#include "cogs/render/resources.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace cogs::render {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const Vec2 &) const = default;
};

using Matrix4 = std::array<float, 16>; // column-major, as WGSL's mat4x4f expects

// A 2D view of the world. World units are pixels at zoom 1, y points down as on screen, and
// position is the world point at the viewport's centre. SpriteBatch puts view_projection() in
// its camera uniform buffer when it flushes.
struct Camera2D {
    Vec2 position;
    float zoom = 1.0f; // screen pixels per world unit
    Vec2 viewport;     // in pixels, eg the renderer's width() and height()

    Matrix4 view_projection() const; // world to clip space
    Vec2 world_to_screen(Vec2 world) const;
    Vec2 screen_to_world(Vec2 screen) const; // eg a pointer position
};

// Texture coordinates of the part of a texture a sprite shows; 0,0 is the top left.
struct UvRect {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};

// How a sprite's pixels get their colour.
enum class SpriteShading : std::uint8_t {
    Image, // the texel, tinted
    Msdf,  // a multi-channel signed distance field, eg a glyph from a font atlas, tinted
    Box,   // `color` alone, with rounded corners and a border; ignores the texture
};
constexpr std::size_t sprite_shading_count = 3;

struct Sprite {
    Vec2 position; // of the centre, in world units
    Vec2 size;
    float rotation = 0.0f; // radians about the centre, clockwise on screen
    UvRect uv;
    Color color{1.0, 1.0, 1.0, 1.0};  // multiplies the texture; straight alpha
    std::int32_t layer = 0;           // higher layers draw over lower ones
    const Texture *texture = nullptr; // must live until the flush; null draws `color` alone
    SpriteShading shading = SpriteShading::Image;
    float distance_range = 0.0f; // Msdf only: the field's range in texels, from the atlas
    // Box only, in world units
    float corner_radius = 0.0f;             // at most half the shorter side takes effect
    float border_width = 0.0f;              // drawn inside the box
    Color border_color{0.0, 0.0, 0.0, 1.0}; // straight alpha; replaces `color` under the border
};

// Consecutive sprites in draw order that share a texture and shading, so one instanced draw
// covers them.
struct SpriteRun {
    const Texture *texture = nullptr;
    SpriteShading shading = SpriteShading::Image;
    std::uint32_t first = 0; // position in SpriteList::order()
    std::uint32_t count = 0;
};

// The sprites of one frame in a FrameArena, and the order they draw in. GPU-free, so the order
// can be tested without a device. The list empties itself once its arena has been reset, so it
// never holds a pointer from an earlier frame.
class SpriteList {
  public:
    explicit SpriteList(FrameArena &arena) : arena_(&arena) {}

    FrameArena &arena() const { return *arena_; }

    void add(const Sprite &sprite); // dropped, having logged, when the arena is out of memory
    void clear();

    std::size_t size() const;
    std::span<const Sprite> sprites() const; // in submission order

    // Sorts by layer, then by texture and shading in the order each pair was first added, then
    // by submission, and groups the result into runs. Adding afterwards needs another sort().
    void sort();
    std::span<const std::uint32_t> order() const; // indices into sprites(), in draw order
    std::span<const SpriteRun> runs() const;

  private:
    struct SortKey;

    bool current() const { return arena_->reset_count() == arena_resets_; }
    void forget_if_arena_reset();
    template <class T> bool reserve(T *&data, std::size_t &capacity, std::size_t needed);

    FrameArena *arena_;
    std::uint64_t arena_resets_ = 0; // arena_->reset_count() when the arrays below were made
    Sprite *sprites_ = nullptr;
    std::size_t sprite_count_ = 0;
    std::size_t sprite_capacity_ = 0;
    std::uint32_t *order_ = nullptr;
    std::size_t order_count_ = 0; // equals sprite_count_ once sorted
    SpriteRun *runs_ = nullptr;
    std::size_t run_count_ = 0;
};

// Draws a frame's sprites in as few instanced draws as their layers, textures and shading allow,
// through shaders/sprite.wgsl (Image), shaders/text.wgsl (Msdf) or shaders/box.wgsl (Box) with
// premultiplied-alpha blending. Collect with draw(), then flush() inside the renderer's frame, as
// often as there are cameras to draw through.
class SpriteBatch {
  public:
    explicit SpriteBatch(FrameArena &arena) : list_(arena) {}

    // Needs a Ready renderer that outlives the batch's use; false, having logged, on failure.
    bool create(const Renderer &renderer);
    bool valid() const { return renderer_ != nullptr; }

    void draw(const Sprite &sprite) { list_.add(sprite); }
    std::size_t size() const { return list_.size(); }

    // Draws everything since the last flush through camera, then empties the batch. Each flush
    // in a frame draws over the ones before it, with its own camera and instance data.
    void flush(RenderPass &pass, const Camera2D &camera);

  private:
    struct CachedBindGroup {
        std::uint64_t texture_serial = 0;
        SpriteShading shading = SpriteShading::Image;
        BindGroup bind_group;
        std::uint64_t used_frame = 0;
    };

    struct ShadingPipeline {
        Shader shader;
        Pipeline pipeline;
    };

    // one flush's camera: queue writes all land before the frame is submitted, so each flush in
    // a frame needs a buffer of its own
    struct CameraSlot {
        Buffer buffer;
        std::array<BindGroup, sprite_shading_count> groups; // per SpriteShading
    };

    bool create_pipeline(SpriteShading shading, std::string_view wgsl, std::string_view label);
    ShadingPipeline &pipeline(SpriteShading shading) {
        return pipelines_[static_cast<std::size_t>(shading)];
    }
    const BindGroup *texture_bind_group(const Texture &texture, SpriteShading shading,
                                        std::uint64_t frame);
    CameraSlot *camera_slot(std::size_t index);
    bool reserve_instances(std::size_t count);

    SpriteList list_;
    const Renderer *renderer_ = nullptr;
    std::array<ShadingPipeline, sprite_shading_count> pipelines_;
    std::vector<CameraSlot> cameras_; // one per flush of the busiest frame so far
    Sampler sampler_;
    Texture white_; // what a sprite without a texture samples
    Buffer instances_;
    std::size_t instances_used_ = 0; // by this frame's earlier flushes, which later ones follow
    std::vector<CachedBindGroup> bind_groups_; // per texture, kept while used every frame
    std::uint64_t flushed_frame_ = 0;
    std::size_t flushes_this_frame_ = 0;
};

} // namespace cogs::render
