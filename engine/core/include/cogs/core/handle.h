#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace cogs {

// A weak reference to an object in a pool: a slot index plus the generation the slot had when the
// object was made. Packed into one 64-bit integer so a handle can cross into Lua as an integer.
// Tag only keeps handles of different pools apart at compile time.
template <class Tag> class Handle {
  public:
    constexpr Handle() = default; // the null handle

    static constexpr Handle from_parts(std::uint32_t index, std::uint32_t generation) {
        return Handle((static_cast<std::uint64_t>(generation) << 32) | index);
    }
    static constexpr Handle from_value(std::uint64_t value) { return Handle(value); }

    constexpr std::uint64_t value() const { return value_; }
    constexpr std::uint32_t index() const { return static_cast<std::uint32_t>(value_); }
    constexpr std::uint32_t generation() const { return static_cast<std::uint32_t>(value_ >> 32); }
    constexpr bool is_null() const { return value_ == 0; }

    friend constexpr bool operator==(Handle, Handle) = default;

  private:
    constexpr explicit Handle(std::uint64_t value) : value_(value) {}

    std::uint64_t value_ = 0; // generation in the high half, index in the low half
};

} // namespace cogs

template <class Tag> struct std::hash<cogs::Handle<Tag>> {
    std::size_t operator()(cogs::Handle<Tag> handle) const noexcept {
        return std::hash<std::uint64_t>{}(handle.value());
    }
};
