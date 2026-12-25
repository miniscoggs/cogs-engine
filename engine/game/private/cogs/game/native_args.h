#pragma once

// For engine/game and the runtime modules only: reading a native's arguments. Every native has its
// runtime in its first upvalue and the module it belongs to in its second, which these find them by.

#include "cogs/game/runtime_module.h"
#include "cogs/view/view_tree.h"

#include <lua.h>

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>

namespace cogs::game {

view::ViewTree &native_tree(lua_State *state);
RuntimeModule &native_module(lua_State *state); // only for a module's own natives

// The live node at argument `index`. A wrong or stale handle raises a script error naming the
// function when handles are strict; else it is logged once and the native should do nothing.
std::optional<view::NodeHandle> native_node(lua_State *state, int index, const char *function);

template <typename T, std::size_t N> using OptionNames = std::array<std::pair<const char *, T>, N>;

template <typename T, std::size_t N>
std::optional<T> find_option(std::string_view name, const OptionNames<T, N> &names) {
    for (const auto &[option_name, option] : names) {
        if (name == option_name) {
            return option;
        }
    }
    return std::nullopt;
}

inline constexpr OptionNames<view::HorizontalAnchor, 3> horizontal_names = {{
    {"left", view::HorizontalAnchor::Left},
    {"centre", view::HorizontalAnchor::Centre},
    {"right", view::HorizontalAnchor::Right},
}};

inline constexpr OptionNames<view::VerticalAnchor, 3> vertical_names = {{
    {"top", view::VerticalAnchor::Top},
    {"middle", view::VerticalAnchor::Middle},
    {"bottom", view::VerticalAnchor::Bottom},
}};

} // namespace cogs::game
