#pragma once

#include "cogs/core/memory.h"

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace cogs {

// A bump allocator for memory that lives one frame: allocation is a pointer bump in one fixed
// block, nothing is freed singly, and reset() hands everything back at once. When the block is
// full, allocations fall back to the upstream allocator, are counted, and are freed by reset().
// Not thread-safe; give each thread its own.
class FrameArena final : public Allocator {
  public:
    // The block and every fallback come from upstream, so pick a tracked category's allocator.
    explicit FrameArena(std::size_t capacity,
                        Allocator &upstream = memory::allocator(MemCategory::core));
    ~FrameArena() override;
    FrameArena(const FrameArena &) = delete;
    FrameArena &operator=(const FrameArena &) = delete;

    // Null only if the block is full and upstream is out of memory. A size of 0 still returns a
    // valid pointer, but it may equal the next allocation's.
    void *allocate(std::size_t size, std::size_t alignment = alignof(std::max_align_t)) override;
    void deallocate(void * /*ptr*/, std::size_t /*size*/, std::size_t /*alignment*/) override {}

    // Constructs a T in the arena. Destructors never run, so T must not need one.
    template <class T, class... Args> T *make(Args &&...args) {
        static_assert(std::is_trivially_destructible_v<T>, "the arena never runs destructors");
        void *ptr = allocate(sizeof(T), alignof(T));
        return ptr != nullptr ? new (ptr) T(std::forward<Args>(args)...) : nullptr;
    }

    // Space for count uninitialised Ts, eg per-frame vertex data.
    template <class T> T *allocate_array(std::size_t count) {
        static_assert(std::is_trivially_destructible_v<T>, "the arena never runs destructors");
        if (count > SIZE_MAX / sizeof(T)) {
            return nullptr;
        }
        return static_cast<T *>(allocate(count * sizeof(T), alignof(T)));
    }

    // Frees the fallbacks and empties the block. Every pointer the arena gave out is now invalid.
    void reset();

    std::size_t capacity() const { return capacity_; }
    std::size_t used() const { return used_; } // block bytes since reset, padding included
    std::size_t fallback_bytes() const { return fallback_bytes_; }               // since reset
    std::size_t fallback_count() const { return fallback_count_; }               // since reset
    std::uint64_t total_fallback_count() const { return total_fallback_count_; } // ever
    // reset() calls so far, so a holder of arena memory can tell its pointers have gone
    std::uint64_t reset_count() const { return reset_count_; }

    // The most used() + fallback_bytes() reached between two resets: the capacity that would have
    // needed no fallback.
    std::size_t high_water() const { return high_water_; }

  private:
    struct Fallback; // header in front of each fallback allocation, linking them for reset()

    void *allocate_fallback(std::size_t size, std::size_t alignment);
    void note_high_water();

    Allocator *upstream_;
    unsigned char *block_;
    std::size_t capacity_;
    std::size_t used_ = 0;
    Fallback *fallbacks_ = nullptr;
    std::size_t fallback_bytes_ = 0;
    std::size_t fallback_count_ = 0;
    std::uint64_t total_fallback_count_ = 0;
    std::size_t high_water_ = 0;
    std::uint64_t reset_count_ = 0;
};

} // namespace cogs
