// The functions in cogs_native that packages/engine/src/native.d.ts declares, past log and guard
// (which the ScriptHost registers). Plain Lua C functions: setters return nothing, creating
// returns a handle, reading a value is a query. Each finds its runtime through its first upvalue.

#include "runtime_impl.h"

#include "cogs/core/version.h"
#include "cogs/game/native_args.h"
#include "cogs/input/binding_names.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace cogs::game {

namespace {

using view::NodeHandle;
using view::TweenHandle;

constexpr std::array<const char *, 8> kind_names = {"null",  "node",        "tween", "texture",
                                                    "font",  "sound",       "asset scope",
                                                    "voice"};

constexpr float min_ui_scale = 0.75f;
constexpr float max_ui_scale = 1.5f;

RuntimeState &runtime(lua_State *state) {
    return *static_cast<RuntimeState *>(lua_touserdata(state, lua_upvalueindex(1)));
}

void push_handle(lua_State *state, HandleKind kind, std::uint64_t value) {
    if ((value & 0xFFFFFFFFu) > packed_index_mask) {
        luaL_error(state, "more than %d %ss are alive at once",
                   static_cast<int>(packed_index_mask + 1),
                   kind_names[static_cast<std::size_t>(kind)]);
    }
    lua_pushinteger(state, pack_handle(kind, value));
}

struct Unpacked {
    HandleKind kind = HandleKind::Null;
    std::uint64_t value = 0;
};

Unpacked unpack(lua_Integer packed) {
    auto bits = static_cast<std::uint64_t>(packed);
    auto kind = static_cast<std::uint8_t>((bits >> 24) & 0xFFu);
    if (bits == 0 || kind >= kind_names.size()) {
        return {bits == 0 ? HandleKind::Null : static_cast<HandleKind>(0xFF), 0};
    }
    return {static_cast<HandleKind>(kind), (bits & 0xFFFFFFFF00000000u) | (bits & packed_index_mask)};
}

const char *kind_name(HandleKind kind) {
    auto index = static_cast<std::size_t>(kind);
    return index < kind_names.size() ? kind_names[index] : "unknown";
}

// A wrong or stale handle: raises a script error naming the function when strict, else logs once
// per function. Returns only when lenient, and then the caller does nothing.
void reject(lua_State *state, RuntimeState &impl, const char *function, const char *problem) {
    if (impl.options.strict_handles) {
        luaL_error(state, "cogs_native.%s: %s", function, problem);
    }
    if (impl.reported_functions.insert(function).second) {
        SDL_Log("script: cogs_native.%s: %s; ignored (logged once)", function, problem);
    }
}

// The handle of `kind` at `index`, or nothing (having rejected it) when it is of another kind.
// `allow_null` lets the null handle through, as null.
std::optional<std::uint64_t> handle_arg(lua_State *state, RuntimeState &impl, int index,
                                        HandleKind kind, const char *function,
                                        bool allow_null = false) {
    Unpacked handle = unpack(luaL_checkinteger(state, index));
    if (handle.kind == kind || (allow_null && handle.kind == HandleKind::Null)) {
        return handle.value;
    }
    char problem[96];
    std::snprintf(problem, sizeof(problem), "argument %d is a %s handle, not a %s", index,
                  kind_name(handle.kind), kind_name(kind));
    reject(state, impl, function, problem);
    return std::nullopt;
}

std::optional<NodeHandle> node_arg(lua_State *state, RuntimeState &impl, int index,
                                   const char *function) {
    std::optional<std::uint64_t> value = handle_arg(state, impl, index, HandleKind::Node, function);
    if (!value) {
        return std::nullopt;
    }
    NodeHandle node = NodeHandle::from_value(*value);
    if (!impl.tree.contains(node)) {
        char problem[64];
        std::snprintf(problem, sizeof(problem), "argument %d is a destroyed node", index);
        reject(state, impl, function, problem);
        return std::nullopt;
    }
    return node;
}

std::optional<assets::AssetScope> scope_arg(lua_State *state, RuntimeState &impl, int index,
                                            const char *function) {
    std::optional<std::uint64_t> value =
        handle_arg(state, impl, index, HandleKind::Scope, function);
    if (!value) {
        return std::nullopt;
    }
    assets::AssetScope scope(Handle<assets::AssetScopeTag>::from_value(*value));
    if (!impl.assets.has_scope(scope)) {
        char problem[64];
        std::snprintf(problem, sizeof(problem), "argument %d is a released asset scope", index);
        reject(state, impl, function, problem);
        return std::nullopt;
    }
    return scope;
}

template <typename T>
std::optional<assets::AssetHandle<T>> asset_arg(lua_State *state, RuntimeState &impl,
                                                int index, HandleKind kind, const char *function,
                                                bool allow_null = false) {
    std::optional<std::uint64_t> value = handle_arg(state, impl, index, kind, function, allow_null);
    if (!value) {
        return std::nullopt;
    }
    return assets::AssetHandle<T>::from_slot(Handle<assets::AssetSlotTag>::from_value(*value));
}

std::vector<std::string> string_list_arg(lua_State *state, int index) {
    luaL_checktype(state, index, LUA_TTABLE);
    std::vector<std::string> texts;
    const lua_Integer count = luaL_len(state, index);
    for (lua_Integer position = 1; position <= count; ++position) {
        lua_geti(state, index, position);
        std::size_t length = 0;
        const char *text = luaL_checklstring(state, -1, &length);
        texts.emplace_back(text, length);
        lua_pop(state, 1);
    }
    return texts;
}

float number_arg(lua_State *state, int index) {
    return static_cast<float>(luaL_checknumber(state, index));
}

// An option by name, raising an error that lists the names when it is none of them.
template <typename T, std::size_t N>
T option_arg(lua_State *state, int index, const OptionNames<T, N> &names, const char *function) {
    if (const std::optional<T> option = find_option(luaL_checkstring(state, index), names)) {
        return *option;
    }
    luaL_error(state, "cogs_native.%s: argument %d, '%s', is not a known option", function, index,
               lua_tostring(state, index));
    return names[0].second;
}

constexpr std::array<std::pair<const char *, view::ViewRoot>, 2> root_names = {{
    {"world", view::ViewRoot::World},
    {"screen", view::ViewRoot::Screen},
}};

constexpr std::array<std::pair<const char *, view::TweenProperty>, 5> property_names = {{
    {"position", view::TweenProperty::Position},
    {"rotation", view::TweenProperty::Rotation},
    {"scale", view::TweenProperty::Scale},
    {"opacity", view::TweenProperty::Opacity},
    {"tint", view::TweenProperty::Tint},
}};

constexpr std::array<std::pair<const char *, view::Easing>, 13> easing_names = {{
    {"linear", view::Easing::Linear},
    {"quadIn", view::Easing::QuadIn},
    {"quadOut", view::Easing::QuadOut},
    {"quadInOut", view::Easing::QuadInOut},
    {"cubicIn", view::Easing::CubicIn},
    {"cubicOut", view::Easing::CubicOut},
    {"cubicInOut", view::Easing::CubicInOut},
    {"backIn", view::Easing::BackIn},
    {"backOut", view::Easing::BackOut},
    {"backInOut", view::Easing::BackInOut},
    {"bounceIn", view::Easing::BounceIn},
    {"bounceOut", view::Easing::BounceOut},
    {"bounceInOut", view::Easing::BounceInOut},
}};

constexpr std::array<std::pair<const char *, PauseReason>, 4> pause_reason_names = {{
    {"tactical", PauseReason::Tactical},
    {"menu", PauseReason::Menu},
    {"background", PauseReason::Background},
    {"debug", PauseReason::Debug},
}};

constexpr std::array<std::pair<const char *, view::UiDirection>, 4> direction_options = {{
    {"up", view::UiDirection::Up},
    {"down", view::UiDirection::Down},
    {"left", view::UiDirection::Left},
    {"right", view::UiDirection::Right},
}};

// ---- node

int node_root(lua_State *state) {
    RuntimeState &impl = runtime(state);
    view::ViewRoot root = option_arg(state, 1, root_names, "node_root");
    push_handle(state, HandleKind::Node, impl.tree.root(root).value());
    return 1;
}

int node_create(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> parent = node_arg(state, impl, 1, "node_create");
    push_handle(state, HandleKind::Node, parent ? impl.tree.create(*parent).value() : 0);
    return 1;
}

int node_destroy(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_destroy")) {
        impl.tweens.cancel_node(*node);
        impl.tree.destroy(*node);
    }
    return 0;
}

int node_set_parent(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_parent");
    std::optional<NodeHandle> parent = node_arg(state, impl, 2, "node_set_parent");
    if (node && parent) {
        impl.tree.set_parent(*node, *parent);
    }
    return 0;
}

int node_set_position(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_position")) {
        impl.tree.set_position(*node, {number_arg(state, 2), number_arg(state, 3)});
    }
    return 0;
}

int node_set_rotation(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_rotation")) {
        impl.tree.set_rotation(*node, number_arg(state, 2));
    }
    return 0;
}

int node_set_scale(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_scale")) {
        impl.tree.set_scale(*node, {number_arg(state, 2), number_arg(state, 3)});
    }
    return 0;
}

// node_set_size(node, width, height), or node_set_size(node) to remove the size
int node_set_size(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_size")) {
        std::optional<view::Vec2> size;
        if (!lua_isnoneornil(state, 2)) {
            size = view::Vec2{number_arg(state, 2), number_arg(state, 3)};
        }
        impl.tree.set_size(*node, size);
    }
    return 0;
}

int set_node_flag(lua_State *state, const char *function,
                  bool (view::ViewTree::*set)(NodeHandle, bool)) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, function)) {
        luaL_checktype(state, 2, LUA_TBOOLEAN);
        (impl.tree.*set)(*node, lua_toboolean(state, 2) != 0);
    }
    return 0;
}

int node_set_visible(lua_State *state) {
    return set_node_flag(state, "node_set_visible", &view::ViewTree::set_visible);
}

int node_set_interactive(lua_State *state) {
    return set_node_flag(state, "node_set_interactive", &view::ViewTree::set_interactive);
}

int node_set_focusable(lua_State *state) {
    return set_node_flag(state, "node_set_focusable", &view::ViewTree::set_focusable);
}

int node_set_inert(lua_State *state) {
    return set_node_flag(state, "node_set_inert", &view::ViewTree::set_inert);
}

int node_set_scope(lua_State *state) {
    return set_node_flag(state, "node_set_scope", &view::ViewTree::set_scope);
}

int node_set_opacity(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_opacity")) {
        impl.tree.set_opacity(*node, number_arg(state, 2));
    }
    return 0;
}

int node_set_layer(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_layer")) {
        impl.tree.set_layer(*node, static_cast<std::int32_t>(luaL_checkinteger(state, 2)));
    }
    return 0;
}

int node_set_tint(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_tint")) {
        impl.tree.set_tint(*node, {luaL_checknumber(state, 2), luaL_checknumber(state, 3),
                                   luaL_checknumber(state, 4), luaL_checknumber(state, 5)});
    }
    return 0;
}

// node_set_sprite(node, texture or 0, width, height, pivot_x, pivot_y), keeping the node's tint
int node_set_sprite(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_sprite");
    std::optional<assets::AssetHandle<assets::Texture>> texture = asset_arg<assets::Texture>(
        state, impl, 2, HandleKind::Texture, "node_set_sprite", true);
    if (!node || !texture) {
        return 0;
    }
    view::SpriteDrawable sprite;
    sprite.texture = *texture;
    sprite.size = {number_arg(state, 3), number_arg(state, 4)};
    sprite.pivot = {number_arg(state, 5), number_arg(state, 6)};
    if (std::optional<render::Color> tint = impl.tree.tint(*node)) {
        sprite.tint = *tint;
    }
    impl.tree.set_sprite(*node, sprite);
    return 0;
}

// node_set_text(node, font, size, text, horizontal, vertical, wrap or nil), keeping the node's tint
// as colour
int node_set_text(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_text");
    std::optional<assets::AssetHandle<assets::Font>> font =
        asset_arg<assets::Font>(state, impl, 2, HandleKind::Font, "node_set_text");
    if (!node || !font) {
        return 0;
    }
    view::TextStyle style;
    style.font = *font;
    style.size = number_arg(state, 3);
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, 4, &length);
    style.horizontal = option_arg(state, 5, horizontal_names, "node_set_text");
    style.vertical = option_arg(state, 6, vertical_names, "node_set_text");
    style.wrap = lua_isnoneornil(state, 7) || lua_toboolean(state, 7) != 0;
    if (std::optional<render::Color> tint = impl.tree.tint(*node)) {
        style.color = *tint;
    }
    impl.tree.set_text(*node, style, std::string_view(text, length));
    return 0;
}

// node_set_box(node, corner_radius, border_width, r, g, b, a), the colour being the border's and
// the fill the node's tint
int node_set_box(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_set_box");
    if (!node) {
        return 0;
    }
    view::BoxDrawable box;
    box.corner_radius = number_arg(state, 2);
    box.border_width = number_arg(state, 3);
    box.border_color = {luaL_checknumber(state, 4), luaL_checknumber(state, 5),
                        luaL_checknumber(state, 6), luaL_checknumber(state, 7)};
    if (std::optional<render::Color> tint = impl.tree.tint(*node)) {
        box.fill = *tint;
    }
    impl.tree.set_box(*node, box);
    return 0;
}

int node_clear_drawable(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_clear_drawable")) {
        impl.tree.clear_drawable(*node);
    }
    return 0;
}

// node_alive(node): false once destroyed; never an error for a stale node
int node_alive(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<std::uint64_t> value =
        handle_arg(state, impl, 1, HandleKind::Node, "node_alive", true);
    lua_pushboolean(state, value && impl.tree.contains(NodeHandle::from_value(*value)) ? 1 : 0);
    return 1;
}

int node_position(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_position");
    view::Transform transform = node ? impl.tree.local_transform(*node).value_or(view::Transform{})
                                     : view::Transform{};
    lua_pushnumber(state, transform.position.x);
    lua_pushnumber(state, transform.position.y);
    return 2;
}

int node_world_position(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_world_position");
    view::Transform transform = node ? impl.tree.world_transform(*node).value_or(view::Transform{})
                                     : view::Transform{};
    lua_pushnumber(state, transform.position.x);
    lua_pushnumber(state, transform.position.y);
    return 2;
}

int node_rotation(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_rotation");
    view::Transform transform = node ? impl.tree.local_transform(*node).value_or(view::Transform{})
                                     : view::Transform{};
    lua_pushnumber(state, transform.rotation);
    return 1;
}

int node_scale(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_scale");
    view::Transform transform = node ? impl.tree.local_transform(*node).value_or(view::Transform{})
                                     : view::Transform{};
    lua_pushnumber(state, transform.scale.x);
    lua_pushnumber(state, transform.scale.y);
    return 2;
}

// node_size(node): width and height, or nil twice for a node without a size
int node_size(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_size");
    std::optional<view::Vec2> size = node ? impl.tree.node_size(*node) : std::nullopt;
    if (size) {
        lua_pushnumber(state, size->x);
        lua_pushnumber(state, size->y);
    } else {
        lua_pushnil(state);
        lua_pushnil(state);
    }
    return 2;
}

int node_opacity(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "node_opacity");
    lua_pushnumber(state, node ? impl.tree.opacity(*node).value_or(1.0f) : 1.0f);
    return 1;
}

// ---- view and ui

// view_metrics(): the values metric_names lists
int view_metrics(lua_State *state) {
    const auto values = metric_values(runtime(state).tree);
    for (double value : values) {
        lua_pushnumber(state, value);
    }
    return static_cast<int>(values.size());
}

int ui_set_scale(lua_State *state) {
    RuntimeState &impl = runtime(state);
    float scale = number_arg(state, 1);
    if (scale != scale) {
        return luaL_error(state, "cogs_native.ui_set_scale: the scale is not a number");
    }
    view::DisplayMetrics metrics = impl.tree.metrics();
    metrics.ui_scale = std::clamp(scale, min_ui_scale, max_ui_scale);
    impl.tree.set_metrics(metrics);
    return 0;
}

// ui_focus(node or 0): whether the node took the focus
int ui_focus(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = NodeHandle();
    if (luaL_checkinteger(state, 1) != 0) {
        node = node_arg(state, impl, 1, "ui_focus");
    }
    lua_pushboolean(state, node && impl.ui.set_focus(*node) ? 1 : 0);
    return 1;
}

int ui_focused(lua_State *state) {
    push_handle(state, HandleKind::Node, runtime(state).ui.focused().value());
    return 1;
}

int ui_scope(lua_State *state) {
    push_handle(state, HandleKind::Node, runtime(state).tree.top_scope().value());
    return 1;
}

int ui_move_focus(lua_State *state) {
    view::UiDirection direction = option_arg(state, 1, direction_options, "ui_move_focus");
    lua_pushboolean(state, runtime(state).ui.move_focus(direction) ? 1 : 0);
    return 1;
}

int ui_focus_visible(lua_State *state) {
    lua_pushboolean(state, runtime(state).ui.focus_visible() ? 1 : 0);
    return 1;
}

// ---- tween

// tween_to(node, property, a, b, c, d, duration, delay, easing): a and b are x and y for a
// position or scale, a alone a rotation or opacity, and r, g, b, a a tint
int tween_to(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<NodeHandle> node = node_arg(state, impl, 1, "tween_to");
    view::TweenProperty property = option_arg(state, 2, property_names, "tween_to");
    view::TweenValue target = {number_arg(state, 3), number_arg(state, 4), number_arg(state, 5),
                               number_arg(state, 6)};
    view::TweenTiming timing;
    timing.duration = number_arg(state, 7);
    timing.delay = number_arg(state, 8);
    timing.easing = option_arg(state, 9, easing_names, "tween_to");
    TweenHandle tween = node ? impl.tweens.to(impl.tree, *node, property, target, timing)
                             : TweenHandle();
    push_handle(state, HandleKind::Tween, tween.value());
    return 1;
}

int tween_timer(lua_State *state) {
    RuntimeState &impl = runtime(state);
    push_handle(state, HandleKind::Tween, impl.tweens.timer(number_arg(state, 1)).value());
    return 1;
}

// tween_cancel(tween): a tween that has finished is quietly left alone
int tween_cancel(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<std::uint64_t> value =
        handle_arg(state, impl, 1, HandleKind::Tween, "tween_cancel", true);
    if (value && *value != 0) {
        TweenHandle tween = TweenHandle::from_value(*value);
        if (impl.tweens.active(impl.tree, tween)) {
            impl.tweens.cancel(tween);
        }
    }
    return 0;
}

int tween_active(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<std::uint64_t> value =
        handle_arg(state, impl, 1, HandleKind::Tween, "tween_active", true);
    bool active = value && *value != 0 &&
                  impl.tweens.active(impl.tree, TweenHandle::from_value(*value));
    lua_pushboolean(state, active ? 1 : 0);
    return 1;
}

// ---- asset

int asset_scope(lua_State *state) {
    constexpr std::array<std::pair<const char *, assets::AssetScope>, 2> scope_names = {{
        {"global", assets::AssetScope::Global},
        {"scene", assets::AssetScope::Scene},
    }};
    assets::AssetScope scope = option_arg(state, 1, scope_names, "asset_scope");
    push_handle(state, HandleKind::Scope, scope.handle().value());
    return 1;
}

int asset_create_scope(lua_State *state) {
    RuntimeState &impl = runtime(state);
    assets::AssetScope scope = impl.assets.create_scope();
    impl.created_scopes.push_back(scope);
    push_handle(state, HandleKind::Scope, scope.handle().value());
    return 1;
}

int asset_release_scope(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (std::optional<assets::AssetScope> scope = scope_arg(state, impl, 1, "asset_release_scope")) {
        impl.assets.release_scope(*scope);
        std::erase(impl.created_scopes, *scope);
    }
    return 0;
}

template <typename T> int load_asset(lua_State *state, HandleKind kind, const char *function) {
    RuntimeState &impl = runtime(state);
    std::size_t length = 0;
    const char *path = luaL_checklstring(state, 1, &length);
    std::optional<assets::AssetScope> scope = scope_arg(state, impl, 2, function);
    assets::AssetHandle<T> handle;
    if (scope) {
        handle = impl.assets.load<T>(AssetId(std::string_view(path, length)), *scope);
    }
    push_handle(state, kind, handle.slot().value());
    return 1;
}

int asset_load_texture(lua_State *state) {
    return load_asset<assets::Texture>(state, HandleKind::Texture, "asset_load_texture");
}

int asset_load_font(lua_State *state) {
    return load_asset<assets::Font>(state, HandleKind::Font, "asset_load_font");
}

int asset_load_sound(lua_State *state) {
    return load_asset<assets::Sound>(state, HandleKind::Sound, "asset_load_sound");
}

// asset_state(texture, font or sound): "loading", "ready", "failed" or "unloaded"
int asset_state(lua_State *state) {
    RuntimeState &impl = runtime(state);
    Unpacked handle = unpack(luaL_checkinteger(state, 1));
    auto slot = Handle<assets::AssetSlotTag>::from_value(handle.value);
    assets::AssetState asset_state = assets::AssetState::Unloaded;
    switch (handle.kind) {
    case HandleKind::Texture:
        asset_state = impl.assets.state(assets::AssetHandle<assets::Texture>::from_slot(slot));
        break;
    case HandleKind::Font:
        asset_state = impl.assets.state(assets::AssetHandle<assets::Font>::from_slot(slot));
        break;
    case HandleKind::Sound:
        asset_state = impl.assets.state(assets::AssetHandle<assets::Sound>::from_slot(slot));
        break;
    default: {
        char problem[80];
        std::snprintf(problem, sizeof(problem), "argument 1 is a %s handle, not an asset",
                      kind_name(handle.kind));
        reject(state, impl, "asset_state", problem);
        break;
    }
    }
    constexpr std::array<const char *, 4> state_names = {"loading", "ready", "failed", "unloaded"};
    lua_pushstring(state, state_names[static_cast<std::size_t>(asset_state)]);
    return 1;
}

int asset_texture_size(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<assets::AssetHandle<assets::Texture>> texture = asset_arg<assets::Texture>(
        state, impl, 1, HandleKind::Texture, "asset_texture_size");
    bool ready = texture && impl.assets.state(*texture) == assets::AssetState::Ready;
    const assets::Texture *loaded = ready ? &impl.assets.get(*texture) : nullptr;
    lua_pushinteger(state, loaded != nullptr ? loaded->width : 0);
    lua_pushinteger(state, loaded != nullptr ? loaded->height : 0);
    return 2;
}

int asset_scope_progress(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<assets::AssetScope> scope = scope_arg(state, impl, 1, "asset_scope_progress");
    assets::ScopeProgress progress = scope ? impl.assets.progress(*scope) : assets::ScopeProgress{};
    lua_pushinteger(state, static_cast<lua_Integer>(progress.total));
    lua_pushinteger(state, static_cast<lua_Integer>(progress.ready));
    lua_pushinteger(state, static_cast<lua_Integer>(progress.failed));
    lua_pushinteger(state, static_cast<lua_Integer>(progress.loading));
    return 4;
}

// ---- audio

int audio_play(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<assets::AssetHandle<assets::Sound>> sound =
        asset_arg<assets::Sound>(state, impl, 1, HandleKind::Sound, "audio_play");
    auto volume = static_cast<float>(luaL_optnumber(state, 2, 1.0));
    audio::VoiceHandle voice;
    if (sound) {
        voice = impl.audio.play(impl.assets.get(*sound), volume);
    }
    push_handle(state, HandleKind::Voice, voice.value());
    return 1;
}

// audio_stop(voice): a voice that has finished is quietly left alone
int audio_stop(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<std::uint64_t> value =
        handle_arg(state, impl, 1, HandleKind::Voice, "audio_stop", true);
    audio::VoiceHandle voice = value ? audio::VoiceHandle::from_value(*value) : audio::VoiceHandle();
    if (impl.audio.is_playing(voice)) {
        impl.audio.stop(voice);
    }
    return 0;
}

int audio_playing(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::optional<std::uint64_t> value =
        handle_arg(state, impl, 1, HandleKind::Voice, "audio_playing", true);
    bool playing = value && impl.audio.is_playing(audio::VoiceHandle::from_value(*value));
    lua_pushboolean(state, playing ? 1 : 0);
    return 1;
}

int audio_set_master_volume(lua_State *state) {
    runtime(state).audio.set_master_volume(number_arg(state, 1));
    return 0;
}

// ---- clock

// A script's debug pause is the tools' hold, so it leaves an error's alone.
void set_pause(RuntimeState &impl, PauseReason reason, bool paused) {
    if (reason == PauseReason::Debug) {
        impl.held_by_tools = paused;
        update_debug_pause(impl);
    } else if (paused) {
        impl.clock.pause(reason);
    } else {
        impl.clock.resume(reason);
    }
}

int clock_pause(lua_State *state) {
    set_pause(runtime(state), option_arg(state, 1, pause_reason_names, "clock_pause"), true);
    return 0;
}

int clock_resume(lua_State *state) {
    set_pause(runtime(state), option_arg(state, 1, pause_reason_names, "clock_resume"), false);
    return 0;
}

int clock_paused(lua_State *state) {
    RuntimeState &impl = runtime(state);
    bool paused = lua_isnoneornil(state, 1)
                      ? impl.clock.paused()
                      : impl.clock.paused_for(
                            option_arg(state, 1, pause_reason_names, "clock_paused"));
    lua_pushboolean(state, paused ? 1 : 0);
    return 1;
}

int clock_set_time_scale(lua_State *state) {
    runtime(state).clock.set_time_scale(luaL_checknumber(state, 1));
    return 0;
}

int clock_time_scale(lua_State *state) {
    lua_pushnumber(state, runtime(state).clock.time_scale());
    return 1;
}

int clock_step(lua_State *state) {
    runtime(state).clock.request_step();
    return 0;
}

int clock_play_time(lua_State *state) {
    lua_pushnumber(state, static_cast<double>(runtime(state).clock.play_time_ns()) /
                              nanoseconds_per_second);
    return 1;
}

// ---- input

constexpr std::array<std::pair<const char *, input::CaptureDevice>, 3> capture_device_names = {{
    {"any", input::CaptureDevice::Any},
    {"keyboard", input::CaptureDevice::Keyboard},
    {"controller", input::CaptureDevice::Controller},
}};

input::BindingSource binding_arg(lua_State *state, int index, const char *function) {
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, index, &length);
    const std::optional<input::BindingSource> parsed = input::parse_binding({text, length});
    if (!parsed) {
        luaL_error(state,
                   "cogs_native.%s: '%s' is not a key name, mouse button, controller button "
                   "or axis, touch or drag",
                   function, text);
    }
    return *parsed;
}

// The text in `field` of the table on the stack top.
std::string binding_field(lua_State *state, const char *field) {
    lua_getfield(state, -1, field);
    if (lua_type(state, -1) != LUA_TSTRING) {
        luaL_error(state, "cogs_native.input_set_bindings: a binding's %s is %s, not text", field,
                   luaL_typename(state, -1));
    }
    std::string text = lua_tostring(state, -1);
    lua_pop(state, 1);
    return text;
}

// input_set_bindings(bindings): a list of {action, context, source} tables in place of the game's
// last one; a bad entry raises an error and leaves that one as it was
int input_set_bindings(lua_State *state) {
    RuntimeState &impl = runtime(state);
    luaL_checktype(state, 1, LUA_TTABLE);
    std::vector<GameBinding> bindings;
    const lua_Integer count = luaL_len(state, 1);
    for (lua_Integer index = 1; index <= count; ++index) {
        if (lua_geti(state, 1, index) != LUA_TTABLE) {
            return luaL_error(state, "cogs_native.input_set_bindings: entry %d is not a table",
                              static_cast<int>(index));
        }
        GameBinding binding;
        binding.action = binding_field(state, "action");
        binding.context = binding_field(state, "context");
        if (binding.action.starts_with(ui_action_prefix) || binding.context == ui_context) {
            return luaL_error(state,
                              "cogs_native.input_set_bindings: '%s' in '%s' names the "
                              "engine's own actions",
                              binding.action.c_str(), binding.context.c_str());
        }
        lua_getfield(state, -1, "source");
        binding.source = binding_arg(state, -1, "input_set_bindings");
        lua_pop(state, 2);
        bindings.push_back(std::move(binding));
    }
    impl.bindings = std::move(bindings);
    apply_bindings(impl);
    return 0;
}

int input_set_contexts(lua_State *state) {
    RuntimeState &impl = runtime(state);
    impl.contexts = string_list_arg(state, 1);
    apply_contexts(impl);
    return 0;
}

int input_capture(lua_State *state) {
    RuntimeState &impl = runtime(state);
    const input::CaptureDevice device = option_arg(state, 1, capture_device_names, "input_capture");
    if (impl.input != nullptr) {
        impl.input->begin_capture(device);
    }
    return 0;
}

int input_cancel_capture(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (impl.input != nullptr) {
        impl.input->cancel_capture();
    }
    return 0;
}

int input_label(lua_State *state) {
    RuntimeState &impl = runtime(state);
    const input::BindingSource source = binding_arg(state, 1, "input_label");
    const std::string label =
        impl.input != nullptr ? impl.input->label(source) : input::binding_label(source);
    lua_pushlstring(state, label.data(), label.size());
    return 1;
}

int input_device(lua_State *state) {
    RuntimeState &impl = runtime(state);
    const input::InputDevice device =
        impl.input != nullptr ? impl.input->device() : input::InputDevice::KeyboardMouse;
    lua_pushstring(state, input_device_names[static_cast<std::size_t>(device)]);
    return 1;
}

int input_held(lua_State *state) {
    RuntimeState &impl = runtime(state);
    std::string_view action = luaL_checkstring(state, 1);
    bool held = false;
    for (std::size_t id = 0; id < impl.action_names.size(); ++id) {
        if (impl.action_names[id] == action) {
            held = id < impl.held_actions.size() && impl.held_actions[id];
        }
    }
    lua_pushboolean(state, held ? 1 : 0);
    return 1;
}

// ---- storage

// The game's storage, opened on first use, or null (having logged) when it has no folder.
storage::Storage *open_storage(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (impl.setup.id.empty()) {
        luaL_error(state, "storage works only once startGame has named the game");
    }
    return impl.open_storage();
}

std::string_view text_arg(lua_State *state, int index) {
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, index, &length);
    return {text, length};
}

std::string_view file_name_arg(lua_State *state) {
    const std::string_view name = text_arg(state, 1);
    if (!storage::valid_file_name(name)) {
        luaL_error(state, "'%s' is not a storage file name: lower-case letters, digits, - and _, "
                          "then .json, in one folder at most", lua_tostring(state, 1));
    }
    return name;
}

int push_file(lua_State *state, const std::optional<std::string> &text) {
    if (text) {
        lua_pushlstring(state, text->data(), text->size());
    } else {
        lua_pushnil(state);
    }
    return 1;
}

int push_success(lua_State *state, bool succeeded) {
    lua_pushboolean(state, succeeded ? 1 : 0);
    return 1;
}

int storage_read(lua_State *state) {
    const std::string_view name = file_name_arg(state);
    const storage::Storage *files = open_storage(state);
    return push_file(state, files != nullptr ? files->read(name) : std::nullopt);
}

int storage_read_backup(lua_State *state) {
    const std::string_view name = file_name_arg(state);
    const storage::Storage *files = open_storage(state);
    return push_file(state, files != nullptr ? files->read_backup(name) : std::nullopt);
}

int storage_write(lua_State *state) {
    const std::string_view name = file_name_arg(state);
    const std::string_view text = text_arg(state, 2);
    storage::Storage *files = open_storage(state);
    return push_success(state, files != nullptr && files->write(name, text));
}

int storage_quarantine(lua_State *state) {
    const std::string_view name = file_name_arg(state);
    storage::Storage *files = open_storage(state);
    return push_success(state, files != nullptr && files->quarantine(name));
}

int storage_remove(lua_State *state) {
    const std::string_view name = file_name_arg(state);
    storage::Storage *files = open_storage(state);
    return push_success(state, files != nullptr && files->remove(name));
}

// storage_list(folder): the names of the files in it, "" being beside the folders
int storage_list(lua_State *state) {
    const std::string_view folder = text_arg(state, 1);
    if (!folder.empty() && !storage::valid_game_id(folder)) {
        return luaL_error(state, "'%s' is not a storage folder: lower-case letters, digits, - and _",
                          lua_tostring(state, 1));
    }
    const storage::Storage *files = open_storage(state);
    lua_newtable(state);
    if (files != nullptr) {
        lua_Integer position = 0;
        for (const std::string &name : files->list(folder)) {
            lua_pushlstring(state, name.data(), name.size());
            lua_rawseti(state, -2, ++position);
        }
    }
    return 1;
}

int storage_checksum(lua_State *state) {
    const std::string digits = storage::checksum(text_arg(state, 1));
    lua_pushlstring(state, digits.data(), digits.size());
    return 1;
}

// ---- black_box

// black_box_begin(seed, state_version, real_time)
int black_box_begin(lua_State *state) {
    const std::string_view seed = text_arg(state, 1);
    const lua_Integer state_version = luaL_checkinteger(state, 2);
    runtime(state).black_box.begin(seed, state_version, lua_toboolean(state, 3) != 0);
    return 0;
}

// black_box_action(entry, dev_only)
int black_box_action(lua_State *state) {
    runtime(state).black_box.add_action(text_arg(state, 1), lua_toboolean(state, 2) != 0);
    return 0;
}

int black_box_ticks(lua_State *state) {
    runtime(state).black_box.set_ticks(luaL_checkinteger(state, 1));
    return 0;
}

// black_box_snapshot(state, ticks, log_length)
int black_box_snapshot(lua_State *state) {
    const std::string_view text = text_arg(state, 1);
    const lua_Integer ticks = luaL_checkinteger(state, 2);
    const lua_Integer log_length = luaL_checkinteger(state, 3);
    runtime(state).black_box.set_snapshot(text, ticks, log_length);
    return 0;
}

// ---- app

// app_configure(id, title, design_width, design_height, tick_rate, version, state_version): only while the bundle loads;
// tick_rate 0 is a turn-based game, which gets no ticks
int app_configure(lua_State *state) {
    RuntimeState &impl = runtime(state);
    const char *id = luaL_checkstring(state, 1);
    const char *title = luaL_checkstring(state, 2);
    view::Vec2 design_size = {number_arg(state, 3), number_arg(state, 4)};
    lua_Integer tick_rate = luaL_checkinteger(state, 5);
    const char *game_version = luaL_optstring(state, 6, "0.0.0");
    const lua_Integer state_version = luaL_optinteger(state, 7, 0);
    if (!impl.loading) {
        return luaL_error(state, "cogs_native.app_configure: only startGame configures the app");
    }
    if (!storage::valid_game_id(id)) {
        return luaL_error(state, "cogs_native.app_configure: the id '%s' must be lower-case "
                                 "letters, digits, - and _", id);
    }
    if (design_size.x <= 0.0f || design_size.y <= 0.0f || tick_rate < 0 || tick_rate > 1000) {
        return luaL_error(state, "cogs_native.app_configure: the design size must be positive and "
                                 "the tick rate 0 to 1000");
    }
    impl.setup.id = id;
    impl.setup.version = game_version;
    impl.setup.state_version = state_version;
    impl.setup.title = title;
    impl.setup.design_size = design_size;
    impl.setup.tick_rate = static_cast<std::uint32_t>(tick_rate);
    impl.tree.set_design_size(design_size);
    if (tick_rate > 0) {
        impl.clock = GameClock(static_cast<std::uint32_t>(tick_rate),
                               impl.options.max_ticks_per_frame);
    }
    impl.watch_for_crashes();
    return 0;
}

// Pops the stack top, an argument that is a function or nil, and returns a reference to it.
int take_optional_function(lua_State *state) {
    if (lua_isnil(state, -1)) {
        lua_pop(state, 1);
        return LUA_NOREF;
    }
    luaL_checktype(state, lua_gettop(state), LUA_TFUNCTION);
    return luaL_ref(state, LUA_REGISTRYINDEX);
}

// app_start(frame, save, flush, recover, report): the function the engine calls once a frame with the frame
// batch, the one that returns the game as plain-data text for a reload to carry over and,
// optionally, the one that writes unsaved files before the app closes or goes to the background, the
// one that carries out a rung of the error ladder and the one that writes a report of the game
int app_start(lua_State *state) {
    RuntimeState &impl = runtime(state);
    luaL_checktype(state, 1, LUA_TFUNCTION);
    luaL_checktype(state, 2, LUA_TFUNCTION);
    if (!impl.loading) {
        return luaL_error(state, "cogs_native.app_start: only startGame starts the app");
    }
    lua_settop(state, 5);
    int report_reference = take_optional_function(state);
    int recover_reference = take_optional_function(state);
    int flush_reference = take_optional_function(state);
    int save_reference = luaL_ref(state, LUA_REGISTRYINDEX);
    int frame_reference = luaL_ref(state, LUA_REGISTRYINDEX);
    luaL_unref(state, LUA_REGISTRYINDEX, impl.frame_ref);
    luaL_unref(state, LUA_REGISTRYINDEX, impl.save_ref);
    luaL_unref(state, LUA_REGISTRYINDEX, impl.flush_ref);
    luaL_unref(state, LUA_REGISTRYINDEX, impl.recover_ref);
    luaL_unref(state, LUA_REGISTRYINDEX, impl.report_ref);
    impl.frame_ref = frame_reference;
    impl.save_ref = save_reference;
    impl.flush_ref = flush_reference;
    impl.recover_ref = recover_reference;
    impl.report_ref = report_reference;
    impl.setup.started = true;
    return 0;
}

// app_carried_state(): the text a reload carried over from the previous script, or that
// carry_state_from()'s source finds, while startGame runs; nil otherwise
int app_carried_state(lua_State *state) {
    RuntimeState &impl = runtime(state);
    if (impl.loading && !impl.carried_state && impl.carried_source) {
        impl.carried_state = std::exchange(impl.carried_source, nullptr)(); // asked only once
    }
    if (!impl.loading || !impl.carried_state) {
        lua_pushnil(state);
    } else {
        lua_pushlstring(state, impl.carried_state->data(), impl.carried_state->size());
    }
    return 1;
}

int app_set_camera(lua_State *state) {
    RuntimeState &impl = runtime(state);
    float zoom = number_arg(state, 3);
    if (!(zoom > 0.0f)) {
        return luaL_error(state, "cogs_native.app_set_camera: zoom must be above 0");
    }
    impl.tree.set_camera({{number_arg(state, 1), number_arg(state, 2)}, zoom});
    return 0;
}

int app_quit(lua_State *state) {
    runtime(state).quit_requested = true;
    return 0;
}

int app_set_fullscreen(lua_State *state) {
    luaL_checktype(state, 1, LUA_TBOOLEAN);
    runtime(state).fullscreen_request = lua_toboolean(state, 1) != 0;
    return 0;
}

constexpr std::array<std::pair<const char *, bool GameRuntimeOptions::*>, 2> feature_names = {{
    {"fullscreen", &GameRuntimeOptions::supports_fullscreen},
    {"quit", &GameRuntimeOptions::supports_quit},
}};

int app_supports(lua_State *state) {
    const auto feature = option_arg(state, 1, feature_names, "app_supports");
    lua_pushboolean(state, runtime(state).options.*feature ? 1 : 0);
    return 1;
}

// app_crash_report(): the storage name of the report of the last run's crash, on the first call only;
// nil when there is none
int app_crash_report(lua_State *state) {
    const auto name = std::exchange(runtime(state).crash_report, std::nullopt);
    if (name) {
        lua_pushlstring(state, name->data(), name->size());
    } else {
        lua_pushnil(state);
    }
    return 1;
}

int app_engine_version(lua_State *state) {
    lua_pushstring(state, version());
    return 1;
}

// app_build_info(): a table naming the build that is running
int app_build_info(lua_State *state) {
    const RuntimeState &impl = runtime(state);
    const auto fields = build_fields(impl.setup, impl.script_hash);
    lua_createtable(state, 0, static_cast<int>(fields.size()));
    for (const auto &[name, value] : fields) {
        lua_pushlstring(state, value.data(), value.size());
        lua_setfield(state, -2, name);
    }
    return 1;
}

// app_wall_time(): whole seconds since 1970 in UTC, 0 when the system has no clock
int app_wall_time(lua_State *state) {
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    lua_pushinteger(state, static_cast<lua_Integer>(SDL_NS_TO_SECONDS(now)));
    return 1;
}

// app_collect_garbage(): a full garbage collection at the end of this frame, in place of its step
int app_collect_garbage(lua_State *state) {
    runtime(state).collect_full_requested = true;
    return 0;
}

// ---- debug

// debug_scene_stack(names): the scene ids from the bottom of the stack up, for the exit report
int debug_scene_stack(lua_State *state) {
    runtime(state).scene_stack = string_list_arg(state, 1);
    return 0;
}

int debug_node_count(lua_State *state) {
    lua_pushinteger(state, static_cast<lua_Integer>(runtime(state).tree.size() - 2));
    return 1;
}

int debug_error_count(lua_State *state) {
    lua_pushinteger(state, static_cast<lua_Integer>(runtime(state).script.error_count()));
    return 1;
}

constexpr luaL_Reg natives[] = {
    {"node_root", node_root},
    {"node_create", node_create},
    {"node_destroy", node_destroy},
    {"node_set_parent", node_set_parent},
    {"node_set_position", node_set_position},
    {"node_set_rotation", node_set_rotation},
    {"node_set_scale", node_set_scale},
    {"node_set_size", node_set_size},
    {"node_set_visible", node_set_visible},
    {"node_set_interactive", node_set_interactive},
    {"node_set_focusable", node_set_focusable},
    {"node_set_inert", node_set_inert},
    {"node_set_scope", node_set_scope},
    {"node_set_opacity", node_set_opacity},
    {"node_set_layer", node_set_layer},
    {"node_set_tint", node_set_tint},
    {"node_set_sprite", node_set_sprite},
    {"node_set_text", node_set_text},
    {"node_set_box", node_set_box},
    {"node_clear_drawable", node_clear_drawable},
    {"node_alive", node_alive},
    {"node_position", node_position},
    {"node_world_position", node_world_position},
    {"node_rotation", node_rotation},
    {"node_scale", node_scale},
    {"node_size", node_size},
    {"node_opacity", node_opacity},
    {"view_metrics", view_metrics},
    {"ui_set_scale", ui_set_scale},
    {"ui_focus", ui_focus},
    {"ui_focused", ui_focused},
    {"ui_scope", ui_scope},
    {"ui_move_focus", ui_move_focus},
    {"ui_focus_visible", ui_focus_visible},
    {"tween_to", tween_to},
    {"tween_timer", tween_timer},
    {"tween_cancel", tween_cancel},
    {"tween_active", tween_active},
    {"asset_scope", asset_scope},
    {"asset_create_scope", asset_create_scope},
    {"asset_release_scope", asset_release_scope},
    {"asset_load_texture", asset_load_texture},
    {"asset_load_font", asset_load_font},
    {"asset_load_sound", asset_load_sound},
    {"asset_state", asset_state},
    {"asset_texture_size", asset_texture_size},
    {"asset_scope_progress", asset_scope_progress},
    {"audio_play", audio_play},
    {"audio_stop", audio_stop},
    {"audio_playing", audio_playing},
    {"audio_set_master_volume", audio_set_master_volume},
    {"clock_pause", clock_pause},
    {"clock_resume", clock_resume},
    {"clock_paused", clock_paused},
    {"clock_set_time_scale", clock_set_time_scale},
    {"clock_time_scale", clock_time_scale},
    {"clock_step", clock_step},
    {"clock_play_time", clock_play_time},
    {"input_set_bindings", input_set_bindings},
    {"input_set_contexts", input_set_contexts},
    {"input_capture", input_capture},
    {"input_cancel_capture", input_cancel_capture},
    {"input_label", input_label},
    {"input_device", input_device},
    {"input_held", input_held},
    {"storage_read", storage_read},
    {"storage_read_backup", storage_read_backup},
    {"storage_write", storage_write},
    {"storage_quarantine", storage_quarantine},
    {"storage_remove", storage_remove},
    {"storage_list", storage_list},
    {"storage_checksum", storage_checksum},
    {"black_box_begin", black_box_begin},
    {"black_box_action", black_box_action},
    {"black_box_ticks", black_box_ticks},
    {"black_box_snapshot", black_box_snapshot},
    {"app_configure", app_configure},
    {"app_start", app_start},
    {"app_carried_state", app_carried_state},
    {"app_set_camera", app_set_camera},
    {"app_quit", app_quit},
    {"app_set_fullscreen", app_set_fullscreen},
    {"app_supports", app_supports},
    {"app_crash_report", app_crash_report},
    {"app_engine_version", app_engine_version},
    {"app_build_info", app_build_info},
    {"app_wall_time", app_wall_time},
    {"app_collect_garbage", app_collect_garbage},
    {"debug_scene_stack", debug_scene_stack},
    {"debug_node_count", debug_node_count},
    {"debug_error_count", debug_error_count},
};

#if COGS_DEBUG_HOST
// Stands in for a native, whose own upvalues stay the first two: counts the call and runs it.
int call_counted(lua_State *state) {
    const auto &native =
        *static_cast<const CountedNative *>(lua_touserdata(state, lua_upvalueindex(3)));
    ++*native.calls;
    return native.function(state);
}

void push_native(lua_State *state, RuntimeState &impl, RuntimeModule *module,
                 std::string_view name, lua_CFunction function) {
    std::uint32_t &calls = impl.native_calls[std::string(name.substr(0, name.find('_')))];
    CountedNative &counted = impl.counted_natives.emplace_back(CountedNative{function, &calls});
    lua_pushlightuserdata(state, &impl);
    lua_pushlightuserdata(state, module);
    lua_pushlightuserdata(state, &counted);
    lua_pushcclosure(state, call_counted, 3);
}
#else
void push_native(lua_State *state, RuntimeState &impl, RuntimeModule *module, std::string_view,
                 lua_CFunction function) {
    lua_pushlightuserdata(state, &impl);
    lua_pushlightuserdata(state, module);
    lua_pushcclosure(state, function, 2);
}
#endif

int run_register(lua_State *state) {
    auto *impl = static_cast<RuntimeState *>(lua_touserdata(state, 1));
    if (lua_getglobal(state, "cogs_native") != LUA_TTABLE) {
        return luaL_error(state, "the script host has no cogs_native table");
    }
    const auto add = [&](const char *name, lua_CFunction function, RuntimeModule *module) {
        push_native(state, *impl, module, name, function);
        lua_setfield(state, -2, name);
    };
    for (const luaL_Reg &native : natives) {
        add(native.name, native.func, nullptr);
    }
    for (const auto &module : impl->modules) {
        for (const ModuleNative &native : module->natives()) {
            add(native.name, native.function, module.get());
        }
    }
    return 0;
}

} // namespace

view::ViewTree &native_tree(lua_State *state) { return runtime(state).tree; }

RuntimeModule &native_module(lua_State *state) {
    return *static_cast<RuntimeModule *>(lua_touserdata(state, lua_upvalueindex(2)));
}

std::optional<view::NodeHandle> native_node(lua_State *state, int index, const char *function) {
    return node_arg(state, runtime(state), index, function);
}

void register_natives(RuntimeState &impl, lua_State *state) {
    lua_pushcfunction(state, run_register);
    lua_pushlightuserdata(state, &impl);
    if (lua_pcall(state, 1, 0, 0) != LUA_OK) {
        SDL_Log("game: cannot register the natives: %s", lua_tostring(state, -1));
        lua_pop(state, 1);
    }
}

} // namespace cogs::game
