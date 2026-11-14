#include "cogs/core/arena.h"
#include "cogs/core/memory.h"

#include <SDL3/SDL_stdinc.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <list>
#include <vector>

#ifndef __EMSCRIPTEN__
#include <thread>
#endif

namespace {

bool is_aligned(const void *ptr, std::size_t alignment) {
    return reinterpret_cast<std::uintptr_t>(ptr) % alignment == 0;
}

} // namespace

TEST_CASE("tracked allocations raise and lower the current counts") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator allocator(cogs::MemCategory::render, cogs::heap_allocator(), &tracker);

    void *first = allocator.allocate(100, 8);
    void *second = allocator.allocate(50, 8);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    cogs::CategoryStats render = tracker.stats(cogs::MemCategory::render);
    CHECK(render.current_bytes == 150);
    CHECK(render.current_allocations == 2);

    allocator.deallocate(first, 100, 8);
    render = tracker.stats(cogs::MemCategory::render);
    CHECK(render.current_bytes == 50);
    CHECK(render.current_allocations == 1);

    allocator.deallocate(second, 50, 8);
    render = tracker.stats(cogs::MemCategory::render);
    CHECK(render.current_bytes == 0);
    CHECK(render.current_allocations == 0);
    CHECK(render.total_allocations == 2);
    CHECK(tracker.stats()[cogs::MemCategory::render].total_allocations == 2);
}

TEST_CASE("the peak holds after memory is freed") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator allocator(cogs::MemCategory::audio, cogs::heap_allocator(), &tracker);

    void *large = allocator.allocate(4096, 16);
    void *small = allocator.allocate(64, 16);
    allocator.deallocate(large, 4096, 16);
    allocator.deallocate(small, 64, 16);
    void *again = allocator.allocate(1000, 16);

    cogs::CategoryStats audio = tracker.stats(cogs::MemCategory::audio);
    CHECK(audio.current_bytes == 1000);
    CHECK(audio.peak_bytes == 4096 + 64);
    CHECK(audio.current_allocations == 1);
    CHECK(audio.peak_allocations == 2);
    allocator.deallocate(again, 1000, 16);
}

TEST_CASE("categories are counted separately") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator assets(cogs::MemCategory::assets, cogs::heap_allocator(), &tracker);
    void *ptr = assets.allocate(32, 8);

    cogs::MemoryStats stats = tracker.stats();
    CHECK(stats[cogs::MemCategory::assets].current_bytes == 32);
    for (std::size_t index = 0; index < cogs::mem_category_count; ++index) {
        if (index != static_cast<std::size_t>(cogs::MemCategory::assets)) {
            CHECK(stats.categories[index].peak_bytes == 0);
        }
    }
    assets.deallocate(ptr, 32, 8);
}

TEST_CASE("every category has a name") {
    CHECK(doctest::String(cogs::mem_category_name(cogs::MemCategory::core)) == "core");
    CHECK(doctest::String(cogs::mem_category_name(cogs::MemCategory::scenes)) == "scenes");
    CHECK(doctest::String(cogs::mem_category_name(cogs::MemCategory::count)) == "unknown");
    for (std::size_t index = 0; index < cogs::mem_category_count; ++index) {
        CHECK(doctest::String(cogs::mem_category_name(static_cast<cogs::MemCategory>(index))) !=
              "unknown");
    }
}

TEST_CASE("the heap allocator honours alignment") {
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2) {
        void *ptr = cogs::heap_allocator().allocate(24, alignment);
        REQUIRE(ptr != nullptr);
        CHECK(is_aligned(ptr, alignment));
        cogs::heap_allocator().deallocate(ptr, 24, alignment);
    }
}

TEST_CASE("an allocation the heap cannot hold returns null and is not counted") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator allocator(cogs::MemCategory::assets, cogs::heap_allocator(), &tracker);
    // on web this needs the growable heap cogs_core links with; the default one aborts instead
    CHECK(allocator.allocate(SIZE_MAX / 2, 8) == nullptr);
    CHECK(allocator.allocate(SIZE_MAX / 2, 4096) == nullptr); // the over-aligned path
    CHECK(tracker.stats(cogs::MemCategory::assets).total_allocations == 0);

    cogs::FrameArena arena(64, allocator);
    CHECK(arena.allocate(SIZE_MAX / 2, 8) == nullptr); // too big for the block and for upstream
    CHECK(arena.fallback_count() == 0);
}

#ifndef __EMSCRIPTEN__ // the web build has no threads
TEST_CASE("tracking is thread-safe") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator allocator(cogs::MemCategory::scenes, cogs::heap_allocator(), &tracker);
    constexpr std::uint64_t thread_count = 4;
    constexpr std::uint64_t rounds = 10000;

    std::vector<std::thread> threads;
    for (std::uint64_t thread_index = 0; thread_index < thread_count; ++thread_index) {
        threads.emplace_back([&allocator] {
            for (std::uint64_t round = 0; round < rounds; ++round) {
                void *ptr = allocator.allocate(16, 8);
                allocator.deallocate(ptr, 16, 8);
            }
        });
    }
    for (std::thread &thread : threads) {
        thread.join();
    }

    cogs::CategoryStats scenes = tracker.stats(cogs::MemCategory::scenes);
    CHECK(scenes.current_bytes == 0);
    CHECK(scenes.current_allocations == 0);
    CHECK(scenes.total_allocations == thread_count * rounds);
    CHECK(scenes.peak_allocations >= 1);
    CHECK(scenes.peak_allocations <= thread_count);
}
#endif

TEST_CASE("standard containers allocate through a tracked category") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator allocator(cogs::MemCategory::ui, cogs::heap_allocator(), &tracker);

    {
        std::vector<double, cogs::StdAllocator<double>> values{
            cogs::StdAllocator<double>(allocator)};
        values.reserve(10);
        CHECK(tracker.stats(cogs::MemCategory::ui).current_bytes >= 10 * sizeof(double));

        // a list rebinds the allocator to its node type
        std::list<int, cogs::StdAllocator<int>> items{cogs::StdAllocator<int>(allocator)};
        items.push_back(1);
        items.push_back(2);
        CHECK(tracker.stats(cogs::MemCategory::ui).current_allocations >= 3);
    }
    CHECK(tracker.stats(cogs::MemCategory::ui).current_bytes == 0);
    CHECK(tracker.stats(cogs::MemCategory::ui).current_allocations == 0);

    cogs::StdAllocator<int> by_category(cogs::MemCategory::render);
    CHECK(&by_category.allocator() == &cogs::memory::allocator(cogs::MemCategory::render));
    CHECK(by_category == cogs::StdAllocator<char>(cogs::MemCategory::render));
    CHECK_FALSE(by_category == cogs::StdAllocator<int>(allocator));
}

TEST_CASE("a category allocator reports into the global stats") {
    cogs::CategoryStats before = cogs::memory::stats()[cogs::MemCategory::scripts];
    std::vector<int, cogs::StdAllocator<int>> values{
        cogs::StdAllocator<int>(cogs::MemCategory::scripts)};
    values.resize(256);
    cogs::CategoryStats during = cogs::memory::stats()[cogs::MemCategory::scripts];
    CHECK(during.current_bytes >= before.current_bytes + 256 * sizeof(int));
    CHECK(during.total_allocations > before.total_allocations);
}

TEST_CASE("SDL's allocations are counted as core") {
    // tests/main.cpp installs the hook before any SDL call, as AppHost::init does
    CHECK(cogs::memory::install_sdl_allocator());
    cogs::CategoryStats before = cogs::memory::stats()[cogs::MemCategory::core];

    void *block = SDL_malloc(100);
    REQUIRE(block != nullptr);
    CHECK(is_aligned(block, alignof(std::max_align_t)));
    CHECK(cogs::memory::stats()[cogs::MemCategory::core].current_bytes ==
          before.current_bytes + 100);

    std::memset(block, 0x5A, 100);
    auto *grown = static_cast<unsigned char *>(SDL_realloc(block, 300));
    REQUIRE(grown != nullptr);
    CHECK(grown[99] == 0x5A); // realloc keeps the contents
    CHECK(cogs::memory::stats()[cogs::MemCategory::core].current_bytes ==
          before.current_bytes + 300);
    CHECK(cogs::memory::stats()[cogs::MemCategory::core].current_allocations ==
          before.current_allocations + 1);

    auto *zeroed = static_cast<unsigned char *>(SDL_calloc(4, 8));
    REQUIRE(zeroed != nullptr);
    CHECK(zeroed[0] == 0);
    CHECK(zeroed[31] == 0);
    CHECK(cogs::memory::stats()[cogs::MemCategory::core].current_bytes ==
          before.current_bytes + 332);

    SDL_free(grown);
    SDL_free(zeroed);
    cogs::CategoryStats after = cogs::memory::stats()[cogs::MemCategory::core];
    CHECK(after.current_bytes == before.current_bytes);
    CHECK(after.current_allocations == before.current_allocations);
    CHECK(after.peak_bytes >= before.current_bytes + 332);
}

TEST_CASE("the frame arena bumps and resets to zero") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator upstream(cogs::MemCategory::render, cogs::heap_allocator(), &tracker);
    cogs::FrameArena arena(1024, upstream);
    CHECK(arena.capacity() == 1024);
    CHECK(tracker.stats(cogs::MemCategory::render).current_bytes == 1024); // the block

    auto *first = static_cast<unsigned char *>(arena.allocate(100, 1));
    auto *second = static_cast<unsigned char *>(arena.allocate(28, 1));
    CHECK(second == first + 100);
    CHECK(arena.used() == 128);
    CHECK(arena.fallback_count() == 0);

    arena.reset();
    CHECK(arena.used() == 0);
    CHECK(arena.high_water() == 128);
    CHECK(arena.allocate(16, 1) == first); // the block is reused from the start

    arena.reset();
    arena.allocate(40, 1);
    CHECK(arena.high_water() == 128); // the high-water mark holds across frames
    CHECK(tracker.stats(cogs::MemCategory::render).current_allocations == 1);
}

TEST_CASE("the frame arena falls back to upstream when full and counts it") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator upstream(cogs::MemCategory::render, cogs::heap_allocator(), &tracker);
    {
        cogs::FrameArena arena(256, upstream);
        void *in_block = arena.allocate(200, 1);
        void *spilled = arena.allocate(100, 1);
        void *spilled_again = arena.allocate(300, 1);
        REQUIRE(in_block != nullptr);
        REQUIRE(spilled != nullptr);
        REQUIRE(spilled_again != nullptr);
        std::memset(spilled, 1, 100);
        std::memset(spilled_again, 2, 300);
        CHECK(arena.used() == 200);
        CHECK(arena.fallback_count() == 2);
        CHECK(arena.fallback_bytes() == 400);
        CHECK(arena.total_fallback_count() == 2);
        CHECK(arena.high_water() == 600);
        CHECK(tracker.stats(cogs::MemCategory::render).current_allocations == 3);

        arena.reset();
        CHECK(arena.fallback_count() == 0);
        CHECK(arena.fallback_bytes() == 0);
        CHECK(arena.total_fallback_count() == 2);
        CHECK(tracker.stats(cogs::MemCategory::render).current_bytes == 256);

        arena.allocate(1000, 1); // left for the destructor to free
        CHECK(arena.total_fallback_count() == 3);
    }
    CHECK(tracker.stats(cogs::MemCategory::render).current_bytes == 0);
    CHECK(tracker.stats(cogs::MemCategory::render).current_allocations == 0);
}

TEST_CASE("the frame arena honours alignment in the block and in fallbacks") {
    cogs::FrameArena arena(128);
    for (std::size_t alignment = 1; alignment <= 256; alignment *= 2) {
        arena.allocate(3, 1); // knock the bump pointer off any alignment
        void *ptr = arena.allocate(8, alignment);
        REQUIRE(ptr != nullptr);
        CHECK(is_aligned(ptr, alignment));
    }
    CHECK(arena.fallback_count() > 0); // the larger alignments overflowed the block
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2) {
        void *ptr = arena.allocate(200, alignment); // bigger than the block, so always a fallback
        REQUIRE(ptr != nullptr);
        CHECK(is_aligned(ptr, alignment));
    }
    CHECK(arena.allocate(8) != nullptr);
    CHECK(is_aligned(arena.allocate(8), alignof(std::max_align_t)));
    CHECK(arena.allocate(8, 3) == nullptr); // not a power of two
    CHECK(arena.allocate(8, 0) == nullptr);
}

TEST_CASE("the frame arena constructs objects and arrays") {
    struct Vertex {
        float x;
        float y;
        std::uint32_t color;
    };
    cogs::FrameArena arena(256);
    Vertex *vertex = arena.make<Vertex>(Vertex{1.0f, 2.0f, 0xFF00FF00u});
    REQUIRE(vertex != nullptr);
    CHECK(vertex->y == 2.0f);
    CHECK(is_aligned(vertex, alignof(Vertex)));

    std::uint64_t *values = arena.allocate_array<std::uint64_t>(8);
    REQUIRE(values != nullptr);
    CHECK(is_aligned(values, alignof(std::uint64_t)));
    CHECK(arena.allocate_array<std::uint64_t>(SIZE_MAX / 4) == nullptr); // count * size overflows

    // standard containers can use an arena too; their frees are no-ops until reset
    std::vector<int, cogs::StdAllocator<int>> scratch{cogs::StdAllocator<int>(arena)};
    scratch.push_back(7);
    CHECK(arena.used() > 0);
}

TEST_CASE("a frame arena with no block always falls back") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator upstream(cogs::MemCategory::core, cogs::heap_allocator(), &tracker);
    cogs::FrameArena arena(0, upstream);
    CHECK(arena.capacity() == 0);
    CHECK(tracker.stats(cogs::MemCategory::core).current_allocations == 0);
    CHECK(arena.allocate(16) != nullptr);
    CHECK(arena.fallback_count() == 1);
}
