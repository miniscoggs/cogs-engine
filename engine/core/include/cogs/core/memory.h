#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>

namespace cogs {

// What engine memory is for. Every tracked byte is counted against exactly one category.
enum class MemCategory : std::uint8_t { core, render, audio, assets, scripts, ui, scenes, count };

constexpr std::size_t mem_category_count = static_cast<std::size_t>(MemCategory::count);

// "core", "render" and so on; "unknown" for count or a bad value.
const char *mem_category_name(MemCategory category);

// Cogs' own allocator interface (not std::pmr, which macOS 12's libc++ lacks). deallocate is
// given the same size and alignment that allocate was. allocate returns null when out of memory;
// alignment must be a power of two.
class Allocator {
  public:
    virtual ~Allocator() = default;
    virtual void *allocate(std::size_t size, std::size_t alignment) = 0;
    virtual void deallocate(void *ptr, std::size_t size, std::size_t alignment) = 0;

  protected:
    Allocator() = default;
    Allocator(const Allocator &) = default;
    Allocator &operator=(const Allocator &) = default;
};

// The system heap, untracked. Thread-safe.
Allocator &heap_allocator();

// One category's counts. current_* fall when memory is freed; peak_* never fall.
struct CategoryStats {
    std::uint64_t current_bytes = 0;
    std::uint64_t peak_bytes = 0;
    std::uint64_t current_allocations = 0;
    std::uint64_t peak_allocations = 0;
    std::uint64_t total_allocations = 0; // every allocation ever made, for churn
};

struct MemoryStats {
    std::array<CategoryStats, mem_category_count> categories{};

    const CategoryStats &operator[](MemCategory category) const {
        return categories[static_cast<std::size_t>(category)];
    }
};

// Thread-safe per-category counters. The engine reports into memory::global_tracker(); tests
// make their own so their counts start at zero.
class MemoryTracker {
  public:
    MemoryTracker() = default;
    MemoryTracker(const MemoryTracker &) = delete;
    MemoryTracker &operator=(const MemoryTracker &) = delete;

    void record_allocation(MemCategory category, std::size_t size);
    void record_deallocation(MemCategory category, std::size_t size);

    // A snapshot: each counter is read atomically, but not all of them at the same instant.
    MemoryStats stats() const;
    CategoryStats stats(MemCategory category) const;

  private:
    struct Counters {
        std::atomic<std::uint64_t> current_bytes{0};
        std::atomic<std::uint64_t> peak_bytes{0};
        std::atomic<std::uint64_t> current_allocations{0};
        std::atomic<std::uint64_t> peak_allocations{0};
        std::atomic<std::uint64_t> total_allocations{0};
    };

    std::array<Counters, mem_category_count> counters_;
};

// Forwards to another allocator and counts what passes through against one category.
// Thread-safe when the upstream allocator is.
class TrackedAllocator final : public Allocator {
  public:
    explicit TrackedAllocator(MemCategory category, Allocator &upstream = heap_allocator(),
                              MemoryTracker *tracker = nullptr); // null = the global tracker

    void *allocate(std::size_t size, std::size_t alignment) override;
    void deallocate(void *ptr, std::size_t size, std::size_t alignment) override;

    MemCategory category() const { return category_; }

  private:
    MemCategory category_;
    Allocator *upstream_;
    MemoryTracker *tracker_;
};

namespace memory {

// The tracker the engine's own allocations report into, and that stats() reads.
MemoryTracker &global_tracker();

// The engine-wide counts, for the debug overlay and exit reports.
MemoryStats stats();

// A heap allocator tracked against a category in the global tracker. Lives for the program.
Allocator &allocator(MemCategory category);

// Routes SDL's allocations (SDL_malloc and friends) through the core category. Call it before any
// other SDL function: memory SDL allocated before the switch would be freed through the new
// functions. AppHost::init calls it first; test mains do too. Safe to call twice; false only if
// SDL refused the functions.
bool install_sdl_allocator();

} // namespace memory

// Lets standard containers allocate through a Cogs Allocator, for example
// std::vector<int, StdAllocator<int>> values{StdAllocator<int>(MemCategory::render)};
template <class T> class StdAllocator {
  public:
    using value_type = T;

    explicit StdAllocator(Allocator &allocator) noexcept : allocator_(&allocator) {}
    explicit StdAllocator(MemCategory category) noexcept
        : allocator_(&memory::allocator(category)) {}
    template <class U>
    StdAllocator(const StdAllocator<U> &other) noexcept : allocator_(&other.allocator()) {}

    T *allocate(std::size_t count) {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        void *ptr = allocator_->allocate(count * sizeof(T), alignof(T));
        if (ptr == nullptr) {
            throw std::bad_alloc();
        }
        return static_cast<T *>(ptr);
    }

    void deallocate(T *ptr, std::size_t count) noexcept {
        allocator_->deallocate(ptr, count * sizeof(T), alignof(T));
    }

    Allocator &allocator() const noexcept { return *allocator_; }

    template <class U> bool operator==(const StdAllocator<U> &other) const noexcept {
        return allocator_ == &other.allocator();
    }

  private:
    Allocator *allocator_;
};

// Raw bytes, counted against the category of the allocator they are made with, eg file contents
// (assets) or decoded samples (audio).
using Bytes = std::vector<std::uint8_t, StdAllocator<std::uint8_t>>;

} // namespace cogs
