#pragma once

#include "cogs/core/handle.h"
#include "cogs/core/memory.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Reporting stale-handle use costs nothing on the happy path, but is a debug aid, so it follows
// NDEBUG unless set explicitly.
#ifndef COGS_SLOT_MAP_DEBUG
#ifdef NDEBUG
#define COGS_SLOT_MAP_DEBUG 0
#else
#define COGS_SLOT_MAP_DEBUG 1
#endif
#endif

namespace cogs {

// What a debug build reports when get() or erase() is given a handle that no longer (or never)
// named a live object.
struct StaleHandleReport {
    std::uint32_t index = 0;
    std::uint32_t handle_generation = 0;
    std::uint32_t slot_generation = 0; // the slot's current generation, 0 if index is out of range
    bool index_in_range = false;
};

using StaleHandleReporter = void (*)(const StaleHandleReport &report);

// Replaces the reporter (null restores the default, which logs) and returns the previous one.
StaleHandleReporter set_stale_handle_reporter(StaleHandleReporter reporter);

namespace detail {
void report_stale_handle(const StaleHandleReport &report);
} // namespace detail

// A pool of T addressed by generational handles. Values are stored densely, so iteration is a
// plain array walk; erase moves the last value into the hole, so order is not kept, and any
// insert or erase may move values (pointers from get() last until the next insert or erase).
// A moved-from pool must be assigned to or destroyed, not used.
template <class T, class Tag> class SlotMap {
  public:
    using HandleType = Handle<Tag>;

    // The pool's storage comes from allocator, so pick the category it should count against.
    explicit SlotMap(Allocator &allocator = memory::allocator(MemCategory::core))
        : values_(StdAllocator<T>(allocator)),
          dense_to_slot_(StdAllocator<std::uint32_t>(allocator)),
          slots_(StdAllocator<Slot>(allocator)) {}

    template <class... Args> HandleType emplace(Args &&...args) {
        values_.emplace_back(std::forward<Args>(args)...);
        std::uint32_t index;
        if (free_head_ != no_slot) {
            index = free_head_;
            free_head_ = slots_[index].dense_or_next_free;
            ++slots_[index].generation; // even to odd: live again, with a never-issued generation
        } else {
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.push_back({1, 0});
        }
        slots_[index].dense_or_next_free = static_cast<std::uint32_t>(values_.size() - 1);
        dense_to_slot_.push_back(index);
        return HandleType::from_parts(index, slots_[index].generation);
    }

    HandleType insert(T value) { return emplace(std::move(value)); }

    // False, and in debug a report, for a stale or foreign handle; null is quietly false.
    bool erase(HandleType handle) {
        if (!check(handle)) {
            return false;
        }
        Slot &slot = slots_[handle.index()];
        std::uint32_t dense = slot.dense_or_next_free;
        std::uint32_t last = static_cast<std::uint32_t>(values_.size() - 1);
        if (dense != last) {
            values_[dense] = std::move(values_[last]);
            dense_to_slot_[dense] = dense_to_slot_[last];
            slots_[dense_to_slot_[dense]].dense_or_next_free = dense;
        }
        values_.pop_back();
        dense_to_slot_.pop_back();
        ++slot.generation; // odd to even: free, so every handle to the old object is now stale
        slot.dense_or_next_free = free_head_;
        free_head_ = handle.index();
        return true;
    }

    // Null, and in debug a report, for a stale or foreign handle; null is quietly null.
    T *get(HandleType handle) { return check(handle) ? &values_[dense_of(handle)] : nullptr; }
    const T *get(HandleType handle) const {
        return check(handle) ? &values_[dense_of(handle)] : nullptr;
    }

    // Whether the handle names a live object, without reporting: for handles that may be stale.
    bool contains(HandleType handle) const { return is_live(handle); }

    std::size_t size() const { return values_.size(); }
    bool empty() const { return values_.empty(); }
    std::size_t slot_count() const { return slots_.size(); } // live plus free slots
    void reserve(std::size_t count) {
        values_.reserve(count);
        dense_to_slot_.reserve(count);
        slots_.reserve(count);
    }

    // Dense iteration over the live values, in no particular order.
    T *begin() { return values_.data(); }
    T *end() { return values_.data() + values_.size(); }
    const T *begin() const { return values_.data(); }
    const T *end() const { return values_.data() + values_.size(); }

    // The handle of the value at a dense position, for iterating with handles (0 to size() - 1).
    HandleType handle_at(std::size_t dense_index) const {
        std::uint32_t index = dense_to_slot_[dense_index];
        return HandleType::from_parts(index, slots_[index].generation);
    }

  private:
    struct Slot {
        std::uint32_t generation;         // odd while live, even while free, so 0 is never live
        std::uint32_t dense_or_next_free; // index into values_ while live, next free slot if free
    };

    static constexpr std::uint32_t no_slot = 0xFFFFFFFF;

    bool is_live(HandleType handle) const {
        return handle.index() < slots_.size() &&
               slots_[handle.index()].generation == handle.generation() &&
               (handle.generation() & 1) != 0;
    }

    bool check(HandleType handle) const {
        if (is_live(handle)) {
            return true;
        }
#if COGS_SLOT_MAP_DEBUG
        if (!handle.is_null()) {
            bool in_range = handle.index() < slots_.size();
            detail::report_stale_handle({handle.index(), handle.generation(),
                                         in_range ? slots_[handle.index()].generation : 0,
                                         in_range});
        }
#endif
        return false;
    }

    std::uint32_t dense_of(HandleType handle) const {
        return slots_[handle.index()].dense_or_next_free;
    }

    std::vector<T, StdAllocator<T>> values_;
    // values_[i] lives in slots_[dense_to_slot_[i]]
    std::vector<std::uint32_t, StdAllocator<std::uint32_t>> dense_to_slot_;
    std::vector<Slot, StdAllocator<Slot>> slots_;
    std::uint32_t free_head_ = no_slot;
};

} // namespace cogs
