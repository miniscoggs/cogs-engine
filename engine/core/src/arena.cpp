#include "cogs/core/arena.h"

namespace cogs {

namespace {

constexpr std::size_t block_alignment = 64; // a cache line, so hot per-frame data starts on one

bool is_power_of_two(std::size_t value) { return value != 0 && (value & (value - 1)) == 0; }

std::size_t round_up(std::size_t value, std::size_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

} // namespace

struct FrameArena::Fallback {
    Fallback *next;
    std::size_t total_size; // header included, as given to upstream
    std::size_t alignment;
};

FrameArena::FrameArena(std::size_t capacity, Allocator &upstream)
    : upstream_(&upstream),
      block_(capacity > 0
                 ? static_cast<unsigned char *>(upstream.allocate(capacity, block_alignment))
                 : nullptr),
      capacity_(block_ != nullptr ? capacity : 0) {}

FrameArena::~FrameArena() {
    reset();
    if (block_ != nullptr) {
        upstream_->deallocate(block_, capacity_, block_alignment);
    }
}

void *FrameArena::allocate(std::size_t size, std::size_t alignment) {
    if (!is_power_of_two(alignment)) {
        return nullptr;
    }
    if (block_ != nullptr) {
        auto base = reinterpret_cast<std::uintptr_t>(block_);
        std::size_t offset = round_up(base + used_, alignment) - base;
        if (offset <= capacity_ && size <= capacity_ - offset) {
            used_ = offset + size;
            note_high_water();
            return block_ + offset;
        }
    }
    return allocate_fallback(size, alignment);
}

void *FrameArena::allocate_fallback(std::size_t size, std::size_t alignment) {
    std::size_t fallback_alignment = alignment > alignof(Fallback) ? alignment : alignof(Fallback);
    std::size_t header_size = round_up(sizeof(Fallback), fallback_alignment);
    if (size > SIZE_MAX - header_size) {
        return nullptr;
    }
    std::size_t total_size = header_size + size;
    void *memory = upstream_->allocate(total_size, fallback_alignment);
    if (memory == nullptr) {
        return nullptr;
    }
    fallbacks_ = new (memory) Fallback{fallbacks_, total_size, fallback_alignment};
    fallback_bytes_ += size;
    ++fallback_count_;
    ++total_fallback_count_;
    note_high_water();
    return static_cast<unsigned char *>(memory) + header_size;
}

void FrameArena::note_high_water() {
    std::size_t demand = used_ + fallback_bytes_;
    if (demand > high_water_) {
        high_water_ = demand;
    }
}

void FrameArena::reset() {
    while (fallbacks_ != nullptr) {
        Fallback *fallback = fallbacks_;
        fallbacks_ = fallback->next;
        upstream_->deallocate(fallback, fallback->total_size, fallback->alignment);
    }
    used_ = 0;
    fallback_bytes_ = 0;
    fallback_count_ = 0;
    ++reset_count_;
}

} // namespace cogs
