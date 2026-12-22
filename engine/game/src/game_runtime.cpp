#include "runtime_impl.h"

#include "cogs/script/script_access.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace cogs::game {

namespace {

// The functions native.d.ts declares in cogs_native, generated from it at configure time.
constexpr std::string_view declared_natives[] = {
#include "cogs/game/declared_natives.inc"
};

constexpr std::array<const char *, 8> event_type_names = {
    "actionPressed", "actionReleased", "pointerDown",  "pointerMove",
    "pointerUp",     "resize",         "backgrounded", "foregrounded",
};

std::optional<std::string> read_file(const std::string &path) {
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    if (data == nullptr) {
        return std::nullopt;
    }
    std::string text(static_cast<const char *>(data), size);
    SDL_free(data);
    return text;
}

std::vector<std::string> registered_natives(lua_State *state) {
    std::vector<std::string> names;
    if (lua_getglobal(state, "cogs_native") == LUA_TTABLE) {
        lua_pushnil(state);
        while (lua_next(state, -2) != 0) {
            if (lua_type(state, -2) == LUA_TSTRING) {
                names.emplace_back(lua_tostring(state, -2));
            }
            lua_pop(state, 1);
        }
    }
    lua_pop(state, 1);
    std::sort(names.begin(), names.end());
    return names;
}

void set_number(lua_State *state, const char *field, double value) {
    lua_pushnumber(state, value);
    lua_setfield(state, -2, field);
}

void set_integer(lua_State *state, const char *field, lua_Integer value) {
    lua_pushinteger(state, value);
    lua_setfield(state, -2, field);
}

// Writes one queued event into the table on the stack top. Tables are reused from frame to frame,
// so only the fields of the event's type are current.
void fill_event(lua_State *state, const RuntimeState &impl, const QueuedEvent &event) {
    lua_pushstring(state, event_type_names[static_cast<std::size_t>(event.type)]);
    lua_setfield(state, -2, "type");
    switch (event.type) {
    case EventType::ActionPressed:
    case EventType::ActionReleased: {
        std::string_view name = event.action < impl.action_names.size()
                                    ? std::string_view(impl.action_names[event.action])
                                    : std::string_view();
        lua_pushlstring(state, name.data(), name.size());
        lua_setfield(state, -2, "action");
        break;
    }
    case EventType::PointerDown:
    case EventType::PointerMove:
    case EventType::PointerUp:
        set_integer(state, "id", event.pointer_id);
        lua_pushboolean(state, event.touch ? 1 : 0);
        lua_setfield(state, -2, "touch");
        set_number(state, "x", event.screen.x);
        set_number(state, "y", event.screen.y);
        set_number(state, "worldX", event.world.x);
        set_number(state, "worldY", event.world.y);
        break;
    case EventType::Resize: {
        const auto values = metric_values(impl.tree);
        for (std::size_t index = 0; index < values.size(); ++index) {
            set_number(state, metric_names[index], values[index]);
        }
        break;
    }
    case EventType::Backgrounded:
    case EventType::Foregrounded:
        break;
    }
}

// Fills the frame batch (made on first use) and pushes it.
void push_batch(lua_State *state, RuntimeState &impl) {
    if (impl.batch_ref == LUA_NOREF) {
        lua_createtable(state, 0, 7);
        lua_newtable(state);
        lua_setfield(state, -2, "finished");
        lua_newtable(state);
        lua_setfield(state, -2, "events");
        impl.batch_ref = luaL_ref(state, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(state, LUA_REGISTRYINDEX, impl.batch_ref);
    set_integer(state, "ticks", impl.batch_ticks);
    set_number(state, "alpha", impl.batch_alpha);
    set_number(state, "delta", impl.batch_delta);

    const auto &finished = impl.tweens.finished();
    lua_getfield(state, -1, "finished");
    for (std::size_t index = 0; index < finished.size(); ++index) {
        lua_pushinteger(state, pack_handle(HandleKind::Tween, finished[index].value()));
        lua_rawseti(state, -2, static_cast<lua_Integer>(index + 1));
    }
    lua_pop(state, 1);
    set_integer(state, "finishedCount", static_cast<lua_Integer>(finished.size()));

    lua_getfield(state, -1, "events");
    for (std::size_t index = 0; index < impl.events.size(); ++index) {
        auto position = static_cast<lua_Integer>(index + 1);
        if (lua_rawgeti(state, -1, position) != LUA_TTABLE) {
            lua_pop(state, 1);
            lua_createtable(state, 0, 8);
            lua_pushvalue(state, -1);
            lua_rawseti(state, -3, position);
        }
        fill_event(state, impl, impl.events[index]);
        lua_pop(state, 1);
    }
    lua_pop(state, 1);
    set_integer(state, "eventCount", static_cast<lua_Integer>(impl.events.size()));
}

// Run protected: the frame function with the batch.
int frame_entry(lua_State *state) {
    auto &impl = *static_cast<RuntimeState *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, impl.frame_ref);
    push_batch(state, impl);
    lua_call(state, 1, 0);
    return 0;
}

// Run protected: the save function, keeping the text it returns.
int save_entry(lua_State *state) {
    auto &impl = *static_cast<RuntimeState *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, impl.save_ref);
    lua_call(state, 0, 1);
    std::size_t length = 0;
    const char *text = lua_tolstring(state, -1, &length);
    if (text == nullptr) {
        return luaL_error(state, "the save function returned %s, not text", luaL_typename(state, -1));
    }
    impl.saved_text.assign(text, length);
    return 0;
}

void queue_metrics_change(RuntimeState &impl) {
    if (impl.tree.metrics() == impl.announced_metrics) {
        return;
    }
    impl.announced_metrics = impl.tree.metrics();
    QueuedEvent event;
    event.type = EventType::Resize;
    impl.events.push_back(event);
}

} // namespace

std::array<double, metric_names.size()> metric_values(const view::ViewTree &tree) {
    const view::DisplayMetrics &metrics = tree.metrics();
    const view::Vec2 screen = tree.screen_size();
    const double scale = tree.pixels_per_dp();
    return {screen.x,
            screen.y,
            metrics.pixel_size.x,
            metrics.pixel_size.y,
            metrics.display_scale,
            metrics.ui_scale,
            metrics.safe_insets.left / scale,
            metrics.safe_insets.top / scale,
            metrics.safe_insets.right / scale,
            metrics.safe_insets.bottom / scale};
}

GameRuntime::GameRuntime(assets::Assets &assets, audio::Audio &audio,
                         const GameRuntimeOptions &options)
    : impl_(std::make_unique<RuntimeState>(assets, audio, options)) {
    lua_State *state = script::ScriptHostAccess::state(impl_->script);
    register_natives(*impl_, state);
    set_action_map(input::default_action_map());
#ifndef NDEBUG
    // the typings must name exactly what is registered, or scripts call into nothing
    for (const std::string &name : undeclared_natives()) {
        SDL_Log("game: cogs_native.%s is registered but native.d.ts does not declare it",
                name.c_str());
    }
    for (const std::string &name : missing_natives()) {
        SDL_Log("game: native.d.ts declares cogs_native.%s but nothing registers it",
                name.c_str());
    }
#endif
}

GameRuntime::~GameRuntime() {
    for (assets::AssetScope scope : impl_->created_scopes) {
        impl_->assets.release_scope(scope);
    }
}

bool GameRuntime::load(std::string_view source, std::string_view chunk_name,
                       std::optional<script::SourceMap> map) {
    impl_->script.set_source_map(std::move(map));
    impl_->announced_metrics = impl_->tree.metrics(); // startGame can read them
    impl_->loading = true;
    bool loaded = impl_->script.load(source, chunk_name).ok();
    impl_->loading = false;
    impl_->carried_state.reset();
    if (loaded && !impl_->setup.started) {
        SDL_Log("game: %.*s did not call startGame", static_cast<int>(chunk_name.size()),
                chunk_name.data());
    }
    return loaded && impl_->setup.started;
}

bool GameRuntime::load_file(const std::string &bundle_path) {
    std::optional<std::string> source = read_file(bundle_path);
    if (!source) {
        SDL_Log("game: cannot read the bundle %s: %s", bundle_path.c_str(), SDL_GetError());
        return false;
    }
    std::size_t slash = bundle_path.find_last_of("/\\");
    std::string directory = slash == std::string::npos ? "" : bundle_path.substr(0, slash);
    std::string chunk_name = slash == std::string::npos ? bundle_path : bundle_path.substr(slash + 1);
    std::optional<script::SourceMap> map;
    if (std::optional<std::string> map_json = read_file(bundle_path + ".map")) {
        std::string error;
        map = script::SourceMap::parse(*map_json, directory, error);
        if (!map) {
            SDL_Log("game: ignoring %s.map: %s", bundle_path.c_str(), error.c_str());
        }
    }
    return load(*source, chunk_name, std::move(map));
}

const GameSetup &GameRuntime::setup() const { return impl_->setup; }
const GameRuntimeOptions &GameRuntime::options() const { return impl_->options; }

std::optional<std::string> GameRuntime::save_state() {
    RuntimeState &impl = *impl_;
    if (impl.save_ref == LUA_NOREF) {
        SDL_Log("game: the script registered no save function");
        return std::nullopt;
    }
    lua_State *state = script::ScriptHostAccess::state(impl.script);
    lua_pushcfunction(state, save_entry);
    lua_pushlightuserdata(state, &impl);
    if (script::ScriptHostAccess::call(impl.script, "save", 1)) {
        return std::nullopt;
    }
    return std::move(impl.saved_text);
}

void GameRuntime::carry_state(std::string text) { impl_->carried_state = std::move(text); }

void GameRuntime::continue_from(GameRuntime &previous) {
    RuntimeState &impl = *impl_;
    RuntimeState &old = *previous.impl_;
    bool menu = impl.clock.paused_for(PauseReason::Menu);
    impl.clock.continue_from(old.clock);
    if (menu) {
        impl.clock.pause(PauseReason::Menu);
    } else {
        impl.clock.resume(PauseReason::Menu);
    }
    impl.backgrounded = old.backgrounded;
    impl.events.insert(impl.events.begin(), old.events.begin(), old.events.end());
    old.events.clear();
}

void GameRuntime::share_assets(assets::AssetScope into) {
    for (assets::AssetScope scope : impl_->created_scopes) {
        impl_->assets.share_scope(scope, into);
    }
}

input::ActionMap GameRuntime::action_map() const {
    input::ActionMap map = input::default_action_map();
    for (const GameSetup::Binding &binding : impl_->setup.bindings) {
        map.bind({binding.action, binding.source, binding.code});
    }
    return map;
}

void GameRuntime::set_action_map(const input::ActionMap &map) {
    impl_->action_names.clear();
    for (std::size_t id = 0; id < map.action_count(); ++id) {
        impl_->action_names.emplace_back(map.name(static_cast<input::ActionId>(id)));
    }
    impl_->held_actions.assign(map.action_count(), false);
}

void GameRuntime::queue_input(const input::InputFrame &frame) {
    queue_metrics_change(*impl_);
    for (std::size_t id = 0; id < impl_->held_actions.size(); ++id) {
        impl_->held_actions[id] = frame.held(static_cast<input::ActionId>(id));
    }
    std::span<const input::PointerEvent> pointers = frame.pointer_events();
    for (const input::InputEvent &input_event : frame.events()) {
        QueuedEvent event;
        if (input_event.kind == input::InputEvent::Kind::ActionPressed ||
            input_event.kind == input::InputEvent::Kind::ActionReleased) {
            event.type = input_event.kind == input::InputEvent::Kind::ActionPressed
                             ? EventType::ActionPressed
                             : EventType::ActionReleased;
            event.action = input_event.action;
        } else if (input_event.kind == input::InputEvent::Kind::Pointer &&
                   input_event.pointer < pointers.size()) {
            const input::PointerEvent &pointer = pointers[input_event.pointer];
            constexpr std::array<EventType, 3> pointer_types = {
                EventType::PointerDown, EventType::PointerMove, EventType::PointerUp};
            event.type = pointer_types[static_cast<std::size_t>(pointer.kind)];
            event.pointer_id = pointer.id;
            event.touch = pointer.is_touch;
            view::Vec2 pixel = {pointer.position.x, pointer.position.y};
            event.screen = impl_->tree.window_to_view(view::ViewRoot::Screen, pixel);
            event.world = impl_->tree.window_to_view(view::ViewRoot::World, pixel);
        } else {
            continue;
        }
        impl_->events.push_back(event);
    }
}

void GameRuntime::set_backgrounded(bool backgrounded) {
    if (backgrounded == impl_->backgrounded) {
        return;
    }
    impl_->backgrounded = backgrounded;
    if (backgrounded) {
        impl_->clock.pause(PauseReason::Background);
    } else {
        impl_->clock.resume(PauseReason::Background);
    }
    QueuedEvent event;
    event.type = backgrounded ? EventType::Backgrounded : EventType::Foregrounded;
    impl_->events.push_back(event);
}

FrameReport GameRuntime::frame(std::uint64_t real_delta_ns) {
    RuntimeState &impl = *impl_;
    queue_metrics_change(impl);
    StepResult step = impl.clock.advance(real_delta_ns);
    bool real_time = impl.setup.tick_rate > 0;
    FrameReport report;
    report.ticks = real_time ? step.ticks : 0;
    impl.ticks_handed += report.ticks;
    impl.batch_ticks = report.ticks;
    impl.batch_alpha = real_time ? step.alpha : 0.0;
    impl.batch_delta = static_cast<double>(real_delta_ns) / nanoseconds_per_second;
    impl.tweens.update(impl.tree, static_cast<float>(impl.batch_delta));
    if (impl.frame_ref != LUA_NOREF) {
        lua_State *state = script::ScriptHostAccess::state(impl.script);
        lua_pushcfunction(state, frame_entry);
        lua_pushlightuserdata(state, &impl);
        script::ScriptHostAccess::call(impl.script, "frame", 1);
        report.called = true;
    }
    impl.events.clear();
    if (impl.collect_full_requested) {
        impl.collect_full_requested = false;
        impl.script.collect_full();
    } else {
        impl.script.collect_step(impl.options.collect_budget_ns);
    }
    return report;
}

view::ViewTree &GameRuntime::tree() { return impl_->tree; }
view::Tweens &GameRuntime::tweens() { return impl_->tweens; }
GameClock &GameRuntime::clock() { return impl_->clock; }
script::ScriptHost &GameRuntime::script() { return impl_->script; }

std::size_t GameRuntime::node_count() const { return impl_->tree.size() - 2; }
std::uint64_t GameRuntime::error_count() const { return impl_->script.error_count(); }
const std::vector<std::string> &GameRuntime::scene_stack() const { return impl_->scene_stack; }
bool GameRuntime::quit_requested() const { return impl_->quit_requested; }

std::vector<std::string> GameRuntime::undeclared_natives() {
    std::vector<std::string> names;
    for (std::string &name : registered_natives(script::ScriptHostAccess::state(impl_->script))) {
        if (std::find(std::begin(declared_natives), std::end(declared_natives), name) ==
            std::end(declared_natives)) {
            names.push_back(std::move(name));
        }
    }
    return names;
}

std::vector<std::string> GameRuntime::missing_natives() {
    std::vector<std::string> registered =
        registered_natives(script::ScriptHostAccess::state(impl_->script));
    std::vector<std::string> names;
    for (std::string_view name : declared_natives) {
        if (std::find(registered.begin(), registered.end(), name) == registered.end()) {
            names.emplace_back(name);
        }
    }
    return names;
}

} // namespace cogs::game
