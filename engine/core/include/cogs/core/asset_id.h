#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace cogs {

namespace detail {

constexpr char normalise_path_char(char character) {
    if (character == '\\') {
        return '/';
    }
    if (character >= 'A' && character <= 'Z') {
        return static_cast<char>(character - 'A' + 'a');
    }
    return character;
}

constexpr std::uint64_t fnv1a64(std::string_view bytes, bool normalise_path) {
    std::uint64_t hash = 0xcbf29ce484222325ull; // the 64-bit FNV offset basis
    for (char character : bytes) {
        hash ^= static_cast<unsigned char>(normalise_path ? normalise_path_char(character) : character);
        hash *= 0x100000001b3ull; // the 64-bit FNV prime
    }
    return hash;
}

// `path` without the last extension of its final component; a leading dot is a name, eg ".hidden"
constexpr std::string_view path_stem(std::string_view path) {
    std::size_t name_start = 0;
    for (std::size_t position = 0; position < path.size(); ++position) {
        if (path[position] == '/' || path[position] == '\\') {
            name_start = position + 1;
        }
    }
    for (std::size_t end = path.size(); end > name_start + 1; --end) {
        if (path[end - 1] == '.') {
            return path.substr(0, end - 1);
        }
    }
    return path;
}

} // namespace detail

// 64-bit FNV-1a over the bytes as given.
constexpr std::uint64_t fnv1a64(std::string_view bytes) { return detail::fnv1a64(bytes, false); }

// Names an asset by its path within a mount: the FNV-1a hash of the path with '\' as '/', ASCII
// lower-cased and its extension dropped, so "Sprites\Cog.PNG" and "sprites/cog" are one asset.
// The default id, 0, is null.
class AssetId {
  public:
    constexpr AssetId() = default;

    // same hash at compile and run time, so `"a/b"_asset` equals `AssetId(runtime_string)`
    constexpr explicit AssetId(std::string_view path)
        : value_(detail::fnv1a64(detail::path_stem(path), true)) {}

    static constexpr AssetId from_value(std::uint64_t value) {
        AssetId id;
        id.value_ = value;
        return id;
    }

    constexpr std::uint64_t value() const { return value_; }
    constexpr bool is_null() const { return value_ == 0; }

    friend constexpr bool operator==(AssetId, AssetId) = default;
    friend constexpr auto operator<=>(AssetId, AssetId) = default;

  private:
    std::uint64_t value_ = 0;
};

inline namespace literals {

constexpr AssetId operator""_asset(const char* path, std::size_t length) {
    return AssetId(std::string_view(path, length));
}

} // namespace literals

} // namespace cogs

template <> struct std::hash<cogs::AssetId> {
    std::size_t operator()(cogs::AssetId id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value());
    }
};
