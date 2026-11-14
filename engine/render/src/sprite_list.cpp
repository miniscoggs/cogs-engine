// Camera2D and SpriteList: the GPU-free half of the sprite batch, which cogs_tests links.

#include "cogs/render/sprite_batch.h"

#include <SDL3/SDL_log.h>

#include <algorithm>
#include <cstring>

namespace cogs::render {

namespace {

constexpr std::size_t min_capacity = 64;

// what a run shares: one texture through one shading
struct RunKey {
    const Texture *texture;
    SpriteShading shading;

    bool operator==(const RunKey &) const = default;
};

RunKey run_key(const Sprite &sprite) { return {sprite.texture, sprite.shading}; }

// pixels per world unit over half the viewport, or 0 for an empty viewport
float half_view_scale(float zoom, float viewport_extent) {
    return viewport_extent > 0.0f ? 2.0f * zoom / viewport_extent : 0.0f;
}

} // namespace

Matrix4 Camera2D::view_projection() const {
    const float x_scale = half_view_scale(zoom, viewport.x);
    const float y_scale = -half_view_scale(zoom, viewport.y); // clip space y points up
    return {x_scale,
            0,
            0,
            0,
            0,
            y_scale,
            0,
            0,
            0,
            0,
            1,
            0,
            -position.x * x_scale,
            -position.y * y_scale,
            0,
            1};
}

Vec2 Camera2D::world_to_screen(Vec2 world) const {
    return {(world.x - position.x) * zoom + viewport.x * 0.5f,
            (world.y - position.y) * zoom + viewport.y * 0.5f};
}

Vec2 Camera2D::screen_to_world(Vec2 screen) const {
    if (zoom == 0.0f) {
        return position;
    }
    return {(screen.x - viewport.x * 0.5f) / zoom + position.x,
            (screen.y - viewport.y * 0.5f) / zoom + position.y};
}

struct SpriteList::SortKey {
    std::int32_t layer;
    std::uint32_t run_key_order; // when the sprite's texture and shading were first added
    std::uint32_t index;         // submission order, which makes the key unique

    bool operator<(const SortKey &other) const {
        if (layer != other.layer) {
            return layer < other.layer;
        }
        if (run_key_order != other.run_key_order) {
            return run_key_order < other.run_key_order;
        }
        return index < other.index;
    }
};

void SpriteList::forget_if_arena_reset() {
    if (!current()) {
        clear();
    }
}

void SpriteList::clear() {
    arena_resets_ = arena_->reset_count();
    sprites_ = nullptr;
    sprite_count_ = 0;
    sprite_capacity_ = 0;
    order_ = nullptr;
    order_count_ = 0;
    runs_ = nullptr;
    run_count_ = 0;
}

// Grows an arena array by doubling; the old copy stays in the arena until its reset.
template <class T> bool SpriteList::reserve(T *&data, std::size_t &capacity, std::size_t needed) {
    if (needed <= capacity) {
        return true;
    }
    std::size_t grown = std::max({needed, capacity * 2, min_capacity});
    T *larger = arena_->allocate_array<T>(grown);
    if (larger == nullptr) {
        return false;
    }
    if (capacity > 0) {
        std::memcpy(larger, data, capacity * sizeof(T));
    }
    data = larger;
    capacity = grown;
    return true;
}

void SpriteList::add(const Sprite &sprite) {
    forget_if_arena_reset();
    if (!reserve(sprites_, sprite_capacity_, sprite_count_ + 1)) {
        SDL_Log("cogs: sprites: out of memory, dropped a sprite");
        return;
    }
    sprites_[sprite_count_++] = sprite;
    order_count_ = 0; // unsorted again
    run_count_ = 0;
}

std::size_t SpriteList::size() const { return current() ? sprite_count_ : 0; }

std::span<const Sprite> SpriteList::sprites() const { return {sprites_, size()}; }

void SpriteList::sort() {
    forget_if_arena_reset();
    order_count_ = 0;
    run_count_ = 0;
    if (sprite_count_ == 0) {
        return;
    }
    auto *keys = arena_->allocate_array<SortKey>(sprite_count_);
    auto *run_keys = arena_->allocate_array<RunKey>(sprite_count_); // first-added order
    order_ = arena_->allocate_array<std::uint32_t>(sprite_count_);
    runs_ = arena_->allocate_array<SpriteRun>(sprite_count_);
    if (keys == nullptr || run_keys == nullptr || order_ == nullptr || runs_ == nullptr) {
        SDL_Log("cogs: sprites: out of memory, drew nothing this frame");
        return;
    }

    std::uint32_t run_key_count = 0;
    std::uint32_t last_order = 0; // consecutive sprites mostly share a texture
    for (std::uint32_t index = 0; index < sprite_count_; ++index) {
        const RunKey key = run_key(sprites_[index]);
        if (run_key_count == 0 || !(run_keys[last_order] == key)) {
            last_order = 0;
            while (last_order < run_key_count && !(run_keys[last_order] == key)) {
                ++last_order;
            }
            if (last_order == run_key_count) {
                run_keys[run_key_count++] = key;
            }
        }
        keys[index] = {sprites_[index].layer, last_order, index};
    }
    std::sort(keys, keys + sprite_count_);

    for (std::uint32_t position = 0; position < sprite_count_; ++position) {
        order_[position] = keys[position].index;
        const RunKey key = run_key(sprites_[keys[position].index]);
        if (run_count_ == 0 || runs_[run_count_ - 1].texture != key.texture ||
            runs_[run_count_ - 1].shading != key.shading) {
            runs_[run_count_++] = {key.texture, key.shading, position, 0};
        }
        ++runs_[run_count_ - 1].count;
    }
    order_count_ = sprite_count_;
}

std::span<const std::uint32_t> SpriteList::order() const {
    return {order_, current() ? order_count_ : 0};
}

std::span<const SpriteRun> SpriteList::runs() const { return {runs_, current() ? run_count_ : 0}; }

} // namespace cogs::render
