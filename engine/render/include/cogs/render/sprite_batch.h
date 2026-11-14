#pragma once

#include "cogs/core/arena.h"
#include "cogs/render/render_pass.h"
#include "cogs/render/renderer.h"
#include "cogs/render/resources.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace cogs::render {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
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

struct Sprite {
    Vec2 position; // of the centre, in world units
    Vec2 size;
    float rotation = 0.0f; // radians about the centre, clockwise on screen
    UvRect uv;
    Color color{1.0, 1.0, 1.0, 1.0};  // multiplies the texture; straight alpha
    std::int32_t layer = 0;           // higher layers draw over lower ones
    const Texture *texture = nullptr; // must live until the flush; null draws `color` alone
};

// Consecutive sprites in draw order that share a texture, so one instanced draw covers them.
struct SpriteRun {
    const Texture *texture = nullptr;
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

    // Sorts by layer, then by texture in the order each texture was first added, then by
    // submission, and groups the result into runs. Adding afterwards needs another sort().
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

// Draws a frame's sprites in as few instanced draws as their layers and textures allow, through
// shaders/sprite.wgsl with premultiplied-alpha blending. Collect with draw(), then flush() once
// per frame inside the renderer's frame.
class SpriteBatch {
  public:
    explicit SpriteBatch(FrameArena &arena) : list_(arena) {}

    // Needs a Ready renderer that outlives the batch's use; false, having logged, on failure.
    bool create(const Renderer &renderer);
    bool valid() const { return renderer_ != nullptr; }

    void draw(const Sprite &sprite) { list_.add(sprite); }
    std::size_t size() const { return list_.size(); }

    // Draws everything since the last flush through camera, then empties the batch. A second
    // flush in one frame would overwrite the first's buffers before they are used, so it is
    // logged and dropped.
    void flush(RenderPass &pass, const Camera2D &camera);

  private:
    struct CachedBindGroup {
        std::uint64_t texture_serial = 0;
        BindGroup bind_group;
        std::uint64_t used_frame = 0;
    };

    const BindGroup *texture_bind_group(const Texture &texture, std::uint64_t frame);
    bool reserve_instances(std::size_t count);

    SpriteList list_;
    const Renderer *renderer_ = nullptr;
    Shader shader_;
    Pipeline pipeline_;
    Buffer camera_;
    BindGroup camera_group_;
    Sampler sampler_;
    Texture white_; // what a sprite without a texture samples
    Buffer instances_;
    std::vector<CachedBindGroup> bind_groups_; // per texture, kept while used every frame
    std::uint64_t flushed_frame_ = 0;
};

} // namespace cogs::render
