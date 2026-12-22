#include "cogs/ui/ui_module.h"

#include "cogs/game/native_args.h"
#include "cogs/ui/layout_pass.h"

#include <lauxlib.h>
#include <lua.h>

#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace cogs::ui {

namespace {

using view::HorizontalAnchor;
using view::LayoutDirection;
using view::LayoutLength;
using view::LayoutPoint;
using view::LayoutStyle;
using view::VerticalAnchor;

constexpr std::string_view declared_native_names[] = {
#include "cogs/ui/declared_natives.inc"
};

constexpr game::OptionNames<LayoutDirection, 2> direction_names = {{
    {"row", LayoutDirection::Row},
    {"column", LayoutDirection::Column},
}};

constexpr game::OptionNames<LayoutLength, 2> length_names = {{
    {"fit", LayoutLength::fit()},
    {"grow", LayoutLength::grow()},
}};

constexpr game::OptionNames<LayoutPoint, 9> point_names = {{
    {"topLeft", {HorizontalAnchor::Left, VerticalAnchor::Top}},
    {"top", {HorizontalAnchor::Centre, VerticalAnchor::Top}},
    {"topRight", {HorizontalAnchor::Right, VerticalAnchor::Top}},
    {"left", {HorizontalAnchor::Left, VerticalAnchor::Middle}},
    {"centre", {HorizontalAnchor::Centre, VerticalAnchor::Middle}},
    {"right", {HorizontalAnchor::Right, VerticalAnchor::Middle}},
    {"bottomLeft", {HorizontalAnchor::Left, VerticalAnchor::Bottom}},
    {"bottom", {HorizontalAnchor::Centre, VerticalAnchor::Bottom}},
    {"bottomRight", {HorizontalAnchor::Right, VerticalAnchor::Bottom}},
}};

// Raises a script error about the style field whose value is on the stack top.
void reject_field(lua_State *state, const char *field, const char *wanted) {
    const char *value = luaL_tolstring(state, -1, nullptr);
    luaL_error(state, "cogs_native.node_set_layout: %s must be %s, not %s", field, wanted, value);
}

// Pushes a field of the table on the stack top; false, pushing nothing, when it is absent.
bool push_field(lua_State *state, const char *field) {
    if (lua_getfield(state, -1, field) == LUA_TNIL) {
        lua_pop(state, 1);
        return false;
    }
    return true;
}

// The number on the stack top, in [low, high].
float checked_number(lua_State *state, const char *field, float low, float high,
                     const char *wanted) {
    const float value = lua_type(state, -1) == LUA_TNUMBER
                            ? static_cast<float>(lua_tonumber(state, -1))
                            : std::numeric_limits<float>::quiet_NaN();
    if (!(value >= low && value <= high)) {
        reject_field(state, field, wanted);
    }
    return value;
}

float checked_length(lua_State *state, const char *field) {
    return checked_number(state, field, 0.0f, std::numeric_limits<float>::max(),
                          "a number of 0 or more");
}

// These read a field of the style on the stack top, leaving the target alone when it is absent.

void read_length(lua_State *state, const char *field, float &target) {
    if (push_field(state, field)) {
        target = checked_length(state, field);
        lua_pop(state, 1);
    }
}

void read_maximum(lua_State *state, const char *field, float &target) {
    if (push_field(state, field)) {
        target = checked_number(state, field, 0.0f, LayoutStyle::unlimited, "a number of 0 or more");
        lua_pop(state, 1);
    }
}

void read_offset(lua_State *state, const char *field, float &target) {
    if (push_field(state, field)) {
        constexpr float limit = std::numeric_limits<float>::max();
        target = checked_number(state, field, -limit, limit, "a number");
        lua_pop(state, 1);
    }
}

template <typename T, std::size_t N, typename Target>
void read_option(lua_State *state, const char *field, const game::OptionNames<T, N> &names,
                 Target &target) {
    if (push_field(state, field)) {
        std::optional<T> option;
        if (lua_type(state, -1) == LUA_TSTRING) {
            option = game::find_option(lua_tostring(state, -1), names);
        }
        if (!option) {
            reject_field(state, field, "a known option");
        } else {
            target = *option;
        }
        lua_pop(state, 1);
    }
}

// "50%" as 50; nothing for any other text.
std::optional<float> parse_percent(lua_State *state, std::string_view text) {
    if (text.empty() || text.back() != '%') {
        return std::nullopt;
    }
    if (lua_stringtonumber(state, std::string(text.substr(0, text.size() - 1)).c_str()) == 0) {
        return std::nullopt;
    }
    const auto percent = static_cast<float>(lua_tonumber(state, -1));
    lua_pop(state, 1);
    return percent >= 0.0f && percent <= 100.0f ? std::optional<float>(percent) : std::nullopt;
}

void read_size(lua_State *state, const char *field, LayoutLength &target) {
    if (!push_field(state, field)) {
        return;
    }
    if (lua_type(state, -1) == LUA_TSTRING) {
        const std::string_view text = lua_tostring(state, -1);
        if (const std::optional<LayoutLength> named = game::find_option(text, length_names)) {
            target = *named;
        } else if (const std::optional<float> percent = parse_percent(state, text)) {
            target = LayoutLength::percent(*percent);
        } else {
            reject_field(state, field, "a number, 'fit', 'grow' or '0%' to '100%'");
        }
    } else {
        target = LayoutLength::fixed(checked_length(state, field));
    }
    lua_pop(state, 1);
}

// one number for every edge, or a table of edges
void read_padding(lua_State *state, view::EdgeInsets &target) {
    if (!push_field(state, "padding")) {
        return;
    }
    if (lua_istable(state, -1)) {
        read_length(state, "left", target.left);
        read_length(state, "top", target.top);
        read_length(state, "right", target.right);
        read_length(state, "bottom", target.bottom);
    } else {
        const float all = checked_length(state, "padding");
        target = {all, all, all, all};
    }
    lua_pop(state, 1);
}

// The style in the table on the stack top.
LayoutStyle read_style(lua_State *state) {
    LayoutStyle style;
    read_option(state, "direction", direction_names, style.direction);
    read_padding(state, style.padding);
    read_length(state, "gap", style.gap);
    read_size(state, "width", style.width);
    read_size(state, "height", style.height);
    read_length(state, "minWidth", style.min_width);
    read_maximum(state, "maxWidth", style.max_width);
    read_length(state, "minHeight", style.min_height);
    read_maximum(state, "maxHeight", style.max_height);
    read_option(state, "alignX", game::horizontal_names, style.align_x);
    read_option(state, "alignY", game::vertical_names, style.align_y);
    read_option(state, "anchor", point_names, style.anchor);
    read_option(state, "pivot", point_names, style.pivot);
    if (push_field(state, "offset")) {
        if (!lua_istable(state, -1)) {
            reject_field(state, "offset", "a table of x and y");
        }
        read_offset(state, "x", style.offset.x);
        read_offset(state, "y", style.offset.y);
        lua_pop(state, 1);
    }
    if (push_field(state, "edgeToEdge")) {
        style.edge_to_edge = lua_toboolean(state, -1) != 0;
        lua_pop(state, 1);
    }
    return style;
}

int node_set_layout(lua_State *state) {
    const std::optional<view::NodeHandle> node = game::native_node(state, 1, "node_set_layout");
    luaL_checktype(state, 2, LUA_TTABLE);
    if (node) {
        lua_settop(state, 2);
        game::native_tree(state).set_layout(*node, read_style(state));
    }
    return 0;
}

int node_clear_layout(lua_State *state) {
    if (const std::optional<view::NodeHandle> node =
            game::native_node(state, 1, "node_clear_layout")) {
        game::native_tree(state).clear_layout(*node);
    }
    return 0;
}

constexpr game::ModuleNative native_functions[] = {
    {"node_set_layout", node_set_layout},
    {"node_clear_layout", node_clear_layout},
};

class UiModule final : public game::RuntimeModule {
  public:
    std::span<const game::ModuleNative> natives() const override { return native_functions; }
    std::span<const std::string_view> declared_natives() const override {
        return declared_native_names;
    }
    void after_script(view::ViewTree &tree, const assets::Assets &assets) override {
        layout_.run(tree, assets);
    }

  private:
    LayoutPass layout_;
};

} // namespace

std::unique_ptr<game::RuntimeModule> make_ui_module() { return std::make_unique<UiModule>(); }

} // namespace cogs::ui
