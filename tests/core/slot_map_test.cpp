#include "cogs/core/handle.h"
#include "cogs/core/memory.h"
#include "cogs/core/slot_map.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

struct ThingTag {};
struct OtherTag {};
using ThingHandle = cogs::Handle<ThingTag>;
using Things = cogs::SlotMap<int, ThingTag>;

// Records stale-handle reports for the life of one test instead of logging them.
class ReportCapture {
  public:
    ReportCapture() { previous_ = cogs::set_stale_handle_reporter(record); }
    ~ReportCapture() { cogs::set_stale_handle_reporter(previous_); }
    ReportCapture(const ReportCapture &) = delete;
    ReportCapture &operator=(const ReportCapture &) = delete;

    static inline std::vector<cogs::StaleHandleReport> reports;

  private:
    static void record(const cogs::StaleHandleReport &report) { reports.push_back(report); }

    cogs::StaleHandleReporter previous_;
};

} // namespace

TEST_CASE("a handle packs index and generation into 64 bits") {
    static_assert(sizeof(ThingHandle) == sizeof(std::uint64_t));
    constexpr ThingHandle handle = ThingHandle::from_parts(7, 0xFFFFFFFF);
    static_assert(handle.index() == 7);
    static_assert(handle.generation() == 0xFFFFFFFF);
    static_assert(handle.value() == 0xFFFFFFFF00000007);
    static_assert(ThingHandle::from_value(handle.value()) == handle);
    static_assert(ThingHandle().is_null());
    static_assert(!handle.is_null());
    static_assert(ThingHandle::from_parts(7, 1) != ThingHandle::from_parts(7, 3));

    std::unordered_set<ThingHandle> seen{handle, ThingHandle::from_parts(7, 1), handle};
    CHECK(seen.size() == 2);
    CHECK(seen.count(ThingHandle::from_parts(7, 1)) == 1);
}

TEST_CASE("insert and get, and the null handle is never live") {
    Things things;
    ThingHandle first = things.insert(10);
    ThingHandle second = things.emplace(20);
    CHECK(!first.is_null());
    CHECK(first != second);
    CHECK(things.size() == 2);
    REQUIRE(things.get(first) != nullptr);
    CHECK(*things.get(first) == 10);
    CHECK(*things.get(second) == 20);

    *things.get(second) = 25;
    const Things &read_only = things;
    CHECK(*read_only.get(second) == 25);

    ReportCapture capture;
    ReportCapture::reports.clear();
    CHECK(things.get(ThingHandle()) == nullptr);
    CHECK(!things.contains(ThingHandle()));
    CHECK(!things.erase(ThingHandle()));
    CHECK(ReportCapture::reports.empty()); // null means "no object", not a mistake
}

TEST_CASE("a stale handle after erase returns null") {
    ReportCapture capture;
    ReportCapture::reports.clear();
    Things things;
    ThingHandle kept = things.insert(1);
    ThingHandle erased = things.insert(2);

    CHECK(things.erase(erased));
    CHECK(things.get(erased) == nullptr);
    CHECK(!things.contains(erased));
    CHECK(!things.erase(erased)); // a second erase is refused
    CHECK(things.size() == 1);
    CHECK(*things.get(kept) == 1);

    // a handle for a slot that does not exist, eg from another pool, is refused too
    CHECK(things.get(ThingHandle::from_parts(99, 1)) == nullptr);
    // so is one naming a free slot by its current, never-issued generation
    CHECK(things.get(ThingHandle::from_parts(erased.index(), erased.generation() + 1)) == nullptr);
}

TEST_CASE("reuse bumps the generation") {
    ReportCapture capture;
    Things things;
    ThingHandle old_handle = things.insert(1);
    things.erase(old_handle);
    ThingHandle new_handle = things.insert(2);

    CHECK(new_handle.index() == old_handle.index()); // the free slot is reused, not a new one
    CHECK(new_handle.generation() > old_handle.generation());
    CHECK(things.slot_count() == 1);
    CHECK(things.get(old_handle) == nullptr);
    CHECK(*things.get(new_handle) == 2);
}

TEST_CASE("each reuse gives a fresh odd generation, so a live handle is never null") {
    ReportCapture capture;
    Things things;
    ThingHandle handle = things.insert(0);
    std::uint32_t first_generation = handle.generation();
    for (std::uint32_t round = 0; round < 3; ++round) {
        things.erase(handle);
        handle = things.insert(static_cast<int>(round));
    }
    CHECK(handle.generation() == first_generation + 6);
    CHECK(handle.generation() % 2 == 1); // live generations are odd, so 0 never is
}

#if COGS_SLOT_MAP_DEBUG
TEST_CASE("debug builds report stale use with the slot's current generation") {
    ReportCapture capture;
    ReportCapture::reports.clear();
    Things things;
    ThingHandle stale = things.insert(1);
    things.erase(stale);
    ThingHandle reused = things.insert(2);

    CHECK(things.get(stale) == nullptr);
    REQUIRE(ReportCapture::reports.size() == 1);
    cogs::StaleHandleReport report = ReportCapture::reports.back();
    CHECK(report.index == stale.index());
    CHECK(report.handle_generation == stale.generation());
    CHECK(report.slot_generation == reused.generation());
    CHECK(report.index_in_range);

    CHECK(!things.erase(stale));
    CHECK(ReportCapture::reports.size() == 2);

    CHECK(things.get(ThingHandle::from_parts(50, 1)) == nullptr);
    REQUIRE(ReportCapture::reports.size() == 3);
    CHECK(!ReportCapture::reports.back().index_in_range);
    CHECK(ReportCapture::reports.back().slot_generation == 0);

    CHECK(!things.contains(stale)); // the quiet query
    CHECK(ReportCapture::reports.size() == 3);
}
#endif

TEST_CASE("iteration visits exactly the live items") {
    ReportCapture capture;
    cogs::SlotMap<std::string, OtherTag> names;
    std::vector<cogs::Handle<OtherTag>> handles;
    for (int number = 0; number < 10; ++number) {
        handles.push_back(names.insert("name" + std::to_string(number)));
    }
    for (int number = 0; number < 10; number += 3) {
        names.erase(handles[number]); // 0, 3, 6 and 9
    }

    std::unordered_multiset<std::string> visited(names.begin(), names.end());
    CHECK(visited.size() == 6);
    for (int number = 0; number < 10; ++number) {
        bool erased = number % 3 == 0;
        CHECK(visited.count("name" + std::to_string(number)) == (erased ? 0 : 1));
    }

    for (std::size_t dense = 0; dense < names.size(); ++dense) {
        CHECK(names.get(names.handle_at(dense)) == names.begin() + dense);
    }
}

TEST_CASE("move-only values survive the moves erase makes") {
    cogs::SlotMap<std::unique_ptr<int>, ThingTag> boxes;
    ThingHandle first = boxes.emplace(std::make_unique<int>(1));
    ThingHandle second = boxes.emplace(std::make_unique<int>(2));
    boxes.erase(first); // moves the last box into the hole
    REQUIRE(boxes.get(second) != nullptr);
    CHECK(**boxes.get(second) == 2);
}

TEST_CASE("a slot map's storage comes from the allocator it is given") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator audio(cogs::MemCategory::audio, cogs::heap_allocator(), &tracker);
    constexpr std::uint64_t bytes_per_value = sizeof(int) + 3 * sizeof(std::uint32_t);
    {
        Things things(audio);
        ThingHandle first = things.insert(0);
        for (int value = 1; value < 100; ++value) {
            things.insert(value);
        }
        std::uint64_t one_pool = tracker.stats(cogs::MemCategory::audio).current_bytes;
        CHECK(one_pool >= 100 * bytes_per_value);

        Things copy = things; // a copy keeps the allocator, so it counts in the same category
        CHECK(tracker.stats(cogs::MemCategory::audio).current_bytes >=
              one_pool + 100 * bytes_per_value);
        REQUIRE(copy.get(first) != nullptr);
        CHECK(copy.get(first) != things.get(first));
    }
    CHECK(tracker.stats(cogs::MemCategory::audio).current_bytes == 0);
    CHECK(tracker.stats(cogs::MemCategory::audio).current_allocations == 0);
}

TEST_CASE("a slot map counts as core memory unless given an allocator") {
    std::uint64_t before = cogs::memory::stats()[cogs::MemCategory::core].current_bytes;
    {
        Things things;
        things.insert(1);
        CHECK(cogs::memory::stats()[cogs::MemCategory::core].current_bytes > before);
    }
    CHECK(cogs::memory::stats()[cogs::MemCategory::core].current_bytes == before);
}

TEST_CASE("100,000 rounds of insert/erase churn keep the invariants") {
    ReportCapture capture;
    Things things;
    std::unordered_map<ThingHandle, int> live; // the model the slot map must agree with
    std::vector<ThingHandle> erased;
    std::mt19937 random(5150);
    std::size_t peak_live = 0;

    auto check_invariants = [&] {
        REQUIRE(things.size() == live.size());
        REQUIRE(things.slot_count() >= things.size());
        REQUIRE(things.slot_count() <= peak_live); // free slots are reused before new ones
        std::unordered_set<ThingHandle> iterated;
        for (std::size_t dense = 0; dense < things.size(); ++dense) {
            ThingHandle handle = things.handle_at(dense);
            REQUIRE(iterated.insert(handle).second);
            auto model = live.find(handle);
            REQUIRE(model != live.end());
            REQUIRE(things.get(handle) == things.begin() + dense);
            REQUIRE(things.begin()[dense] == model->second);
        }
        for (ThingHandle handle : erased) {
            REQUIRE(!things.contains(handle));
        }
    };

    std::vector<ThingHandle> live_list; // for picking a random live handle
    for (int round = 0; round < 100'000; ++round) {
        bool grow = live_list.empty() || random() % 100 < (live_list.size() < 500 ? 60u : 40u);
        if (grow) {
            int value = static_cast<int>(random());
            ThingHandle handle = things.insert(value);
            REQUIRE(live.emplace(handle, value).second); // never a handle already live
            live_list.push_back(handle);
            peak_live = live.size() > peak_live ? live.size() : peak_live;
        } else {
            std::size_t pick = random() % live_list.size();
            ThingHandle handle = live_list[pick];
            REQUIRE(*things.get(handle) == live[handle]);
            REQUIRE(things.erase(handle));
            live.erase(handle);
            live_list[pick] = live_list.back();
            live_list.pop_back();
            if (erased.size() < 2'000) {
                erased.push_back(handle);
            }
        }
        if (round % 5'000 == 0) {
            check_invariants();
        }
    }
    check_invariants();
}
