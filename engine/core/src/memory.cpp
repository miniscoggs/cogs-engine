#include "cogs/core/memory.h"

#include <SDL3/SDL_stdinc.h>

#include <cstring>
#include <type_traits>

namespace cogs {

namespace {

class HeapAllocator final : public Allocator {
  public:
    void *allocate(std::size_t size, std::size_t alignment) override {
        if (alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
            return ::operator new(size, std::nothrow);
        }
        return ::operator new(size, std::align_val_t(alignment), std::nothrow);
    }

    void deallocate(void *ptr, std::size_t /*size*/, std::size_t alignment) override {
        if (alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
            ::operator delete(ptr);
        } else {
            ::operator delete(ptr, std::align_val_t(alignment));
        }
    }
};

void raise_peak(std::atomic<std::uint64_t> &peak, std::uint64_t value) {
    std::uint64_t seen = peak.load(std::memory_order_relaxed);
    while (value > seen && !peak.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
}

std::array<TrackedAllocator, mem_category_count> make_category_allocators() {
    return {TrackedAllocator(MemCategory::core),    TrackedAllocator(MemCategory::render),
            TrackedAllocator(MemCategory::audio),   TrackedAllocator(MemCategory::assets),
            TrackedAllocator(MemCategory::scripts), TrackedAllocator(MemCategory::ui),
            TrackedAllocator(MemCategory::scenes)};
}

// SDL_free gets no size, so each SDL block carries its size in a header. 16 bytes keeps the
// payload as aligned as the underlying malloc made the block.
constexpr std::size_t sdl_header_size = 16;
static_assert(sdl_header_size >= sizeof(std::size_t) &&
              sdl_header_size >= alignof(std::max_align_t));

struct SdlFunctions {
    SDL_malloc_func malloc_func = nullptr;
    SDL_calloc_func calloc_func = nullptr;
    SDL_realloc_func realloc_func = nullptr;
    SDL_free_func free_func = nullptr;
};

SdlFunctions original_sdl; // written once, before SDL can call the hooks

void *finish_sdl_block(void *block, std::size_t size) {
    if (block == nullptr) {
        return nullptr;
    }
    std::memcpy(block, &size, sizeof(size));
    memory::global_tracker().record_allocation(MemCategory::core, size);
    return static_cast<unsigned char *>(block) + sdl_header_size;
}

void *start_of_sdl_block(void *payload) {
    return static_cast<unsigned char *>(payload) - sdl_header_size;
}

std::size_t sdl_block_size(void *block) {
    std::size_t size;
    std::memcpy(&size, block, sizeof(size));
    return size;
}

bool sdl_size_fits(std::size_t size) { return size <= SIZE_MAX - sdl_header_size; }

void *SDLCALL tracked_sdl_malloc(std::size_t size) {
    return sdl_size_fits(size)
               ? finish_sdl_block(original_sdl.malloc_func(sdl_header_size + size), size)
               : nullptr;
}

void *SDLCALL tracked_sdl_calloc(std::size_t count, std::size_t size) {
    if (size != 0 && count > SIZE_MAX / size) {
        return nullptr;
    }
    std::size_t total = count * size;
    return sdl_size_fits(total)
               ? finish_sdl_block(original_sdl.calloc_func(1, sdl_header_size + total), total)
               : nullptr;
}

void *SDLCALL tracked_sdl_realloc(void *payload, std::size_t size) {
    if (payload == nullptr) {
        return tracked_sdl_malloc(size);
    }
    if (!sdl_size_fits(size)) {
        return nullptr;
    }
    void *block = start_of_sdl_block(payload);
    std::size_t old_size = sdl_block_size(block);
    void *resized = original_sdl.realloc_func(block, sdl_header_size + size);
    if (resized == nullptr) {
        return nullptr; // the old block is untouched and still counted
    }
    memory::global_tracker().record_deallocation(MemCategory::core, old_size);
    return finish_sdl_block(resized, size);
}

void SDLCALL tracked_sdl_free(void *payload) {
    if (payload == nullptr) {
        return;
    }
    void *block = start_of_sdl_block(payload);
    memory::global_tracker().record_deallocation(MemCategory::core, sdl_block_size(block));
    original_sdl.free_func(block);
}

// SDL may free into the tracker during static destruction
static_assert(std::is_trivially_destructible_v<MemoryTracker>);

} // namespace

const char *mem_category_name(MemCategory category) {
    switch (category) {
    case MemCategory::core:
        return "core";
    case MemCategory::render:
        return "render";
    case MemCategory::audio:
        return "audio";
    case MemCategory::assets:
        return "assets";
    case MemCategory::scripts:
        return "scripts";
    case MemCategory::ui:
        return "ui";
    case MemCategory::scenes:
        return "scenes";
    case MemCategory::count:
        break;
    }
    return "unknown";
}

Allocator &heap_allocator() {
    static HeapAllocator *heap =
        new HeapAllocator; // never destroyed: statics free through it at exit
    return *heap;
}

void MemoryTracker::record_allocation(MemCategory category, std::size_t size) {
    Counters &counters = counters_[static_cast<std::size_t>(category)];
    raise_peak(counters.peak_bytes,
               counters.current_bytes.fetch_add(size, std::memory_order_relaxed) + size);
    raise_peak(counters.peak_allocations,
               counters.current_allocations.fetch_add(1, std::memory_order_relaxed) + 1);
    counters.total_allocations.fetch_add(1, std::memory_order_relaxed);
}

void MemoryTracker::record_deallocation(MemCategory category, std::size_t size) {
    Counters &counters = counters_[static_cast<std::size_t>(category)];
    counters.current_bytes.fetch_sub(size, std::memory_order_relaxed);
    counters.current_allocations.fetch_sub(1, std::memory_order_relaxed);
}

CategoryStats MemoryTracker::stats(MemCategory category) const {
    const Counters &counters = counters_[static_cast<std::size_t>(category)];
    CategoryStats result;
    result.current_bytes = counters.current_bytes.load(std::memory_order_relaxed);
    result.peak_bytes = counters.peak_bytes.load(std::memory_order_relaxed);
    result.current_allocations = counters.current_allocations.load(std::memory_order_relaxed);
    result.peak_allocations = counters.peak_allocations.load(std::memory_order_relaxed);
    result.total_allocations = counters.total_allocations.load(std::memory_order_relaxed);
    return result;
}

MemoryStats MemoryTracker::stats() const {
    MemoryStats result;
    for (std::size_t index = 0; index < mem_category_count; ++index) {
        result.categories[index] = stats(static_cast<MemCategory>(index));
    }
    return result;
}

TrackedAllocator::TrackedAllocator(MemCategory category, Allocator &upstream,
                                   MemoryTracker *tracker)
    : category_(category), upstream_(&upstream),
      tracker_(tracker != nullptr ? tracker : &memory::global_tracker()) {}

void *TrackedAllocator::allocate(std::size_t size, std::size_t alignment) {
    void *ptr = upstream_->allocate(size, alignment);
    if (ptr != nullptr) {
        tracker_->record_allocation(category_, size);
    }
    return ptr;
}

void TrackedAllocator::deallocate(void *ptr, std::size_t size, std::size_t alignment) {
    if (ptr == nullptr) {
        return;
    }
    upstream_->deallocate(ptr, size, alignment);
    tracker_->record_deallocation(category_, size);
}

namespace memory {

MemoryTracker &global_tracker() {
    static MemoryTracker tracker; // trivially destructible, so SDL may still report into it at exit
    return tracker;
}

MemoryStats stats() { return global_tracker().stats(); }

Allocator &allocator(MemCategory category) {
    static auto *allocators = // never destroyed, as heap_allocator()
        new std::array<TrackedAllocator, mem_category_count>(make_category_allocators());
    return (*allocators)[static_cast<std::size_t>(category)];
}

bool install_sdl_allocator() {
    static const bool installed = [] {
        global_tracker(); // constructed before SDL can report into it from another thread
        SDL_GetOriginalMemoryFunctions(&original_sdl.malloc_func, &original_sdl.calloc_func,
                                       &original_sdl.realloc_func, &original_sdl.free_func);
        return SDL_SetMemoryFunctions(tracked_sdl_malloc, tracked_sdl_calloc, tracked_sdl_realloc,
                                      tracked_sdl_free);
    }();
    return installed;
}

} // namespace memory

} // namespace cogs
