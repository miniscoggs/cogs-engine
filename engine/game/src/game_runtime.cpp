#include "runtime_impl.h"

#include "cogs/input/binding_names.h"
#include "cogs/script/script_access.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace cogs::game {

namespace {

// The functions native.d.ts declares in cogs_native, generated from it at configure time.
constexpr std::string_view core_natives[] = {
#include "cogs/game/declared_natives.inc"
};

constexpr std::array<const char *, 26> event_type_names = {
    "actionPressed", "actionReleased", "pointerDown",      "pointerMove",
    "pointerUp",     "resize",         "backgrounded",     "foregrounded",
    "inputDevice",   "inputCaptured",  "gamepadConnected", "gamepadDisconnected",
    "uiPress",       "uiRelease",      "uiClick",          "uiEnter",
    "uiLeave",       "uiDragStart",    "uiDrag",           "uiDragEnd",
    "uiOutside",     "uiFocus",        "uiBlur",           "uiNav",
    "uiConfirm",     "uiCancel",
};
static_assert(event_type_names.size() == static_cast<std::size_t>(EventType::UiCancel) + 1);

constexpr std::array<const char *, 4> direction_names = {"up", "down", "left", "right"};

constexpr input::Binding ui_bindings[] = {
    {"ui.up", input::InputSource::Key, SDL_SCANCODE_UP, ui_context},
    {"ui.up", input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_DPAD_UP, ui_context},
    {"ui.up", input::InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_LEFTY, ui_context},
    {"ui.down", input::InputSource::Key, SDL_SCANCODE_DOWN, ui_context},
    {"ui.down", input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_DPAD_DOWN, ui_context},
    {"ui.down", input::InputSource::GamepadAxisPositive, SDL_GAMEPAD_AXIS_LEFTY, ui_context},
    {"ui.left", input::InputSource::Key, SDL_SCANCODE_LEFT, ui_context},
    {"ui.left", input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_DPAD_LEFT, ui_context},
    {"ui.left", input::InputSource::GamepadAxisNegative, SDL_GAMEPAD_AXIS_LEFTX, ui_context},
    {"ui.right", input::InputSource::Key, SDL_SCANCODE_RIGHT, ui_context},
    {"ui.right", input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, ui_context},
    {"ui.right", input::InputSource::GamepadAxisPositive, SDL_GAMEPAD_AXIS_LEFTX, ui_context},
    {"ui.confirm", input::InputSource::Key, SDL_SCANCODE_RETURN, ui_context},
    {"ui.confirm", input::InputSource::Key, SDL_SCANCODE_KP_ENTER, ui_context},
    {"ui.confirm", input::InputSource::Key, SDL_SCANCODE_SPACE, ui_context},
    {"ui.confirm", input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH, ui_context},
    {"ui.cancel", input::InputSource::Key, SDL_SCANCODE_ESCAPE, ui_context},
    {"ui.cancel", input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_EAST, ui_context},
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

// What native.d.ts and the modules' own typings declare.
std::vector<std::string_view> declared_natives(const RuntimeState &impl) {
    std::vector<std::string_view> names(std::begin(core_natives), std::end(core_natives));
    for (const auto &module : impl.modules) {
        const auto declared = module->declared_natives();
        names.insert(names.end(), declared.begin(), declared.end());
    }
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

void set_pointer(lua_State *state, const QueuedEvent &event) {
    set_integer(state, "id", event.pointer_id);
    lua_pushboolean(state, event.touch ? 1 : 0);
    lua_setfield(state, -2, "touch");
    set_number(state, "x", event.screen.x);
    set_number(state, "y", event.screen.y);
    set_number(state, "worldX", event.world.x);
    set_number(state, "worldY", event.world.y);
}

void set_node(lua_State *state, view::NodeHandle node) {
    set_integer(state, "node", pack_handle(HandleKind::Node, node.value()));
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
        set_pointer(state, event);
        break;
    case EventType::UiPress:
    case EventType::UiRelease:
    case EventType::UiClick:
    case EventType::UiEnter:
    case EventType::UiLeave:
    case EventType::UiDragStart:
    case EventType::UiDrag:
    case EventType::UiDragEnd:
    case EventType::UiOutside:
        set_node(state, event.node);
        set_pointer(state, event);
        break;
    case EventType::UiNavigate:
        lua_pushstring(state, direction_names[static_cast<std::size_t>(event.direction)]);
        lua_setfield(state, -2, "direction");
        set_node(state, event.node);
        break;
    case EventType::UiFocus:
    case EventType::UiBlur:
    case EventType::UiConfirm:
    case EventType::UiCancel:
        set_node(state, event.node);
        break;
    case EventType::Resize: {
        const auto values = metric_values(impl.tree);
        for (std::size_t index = 0; index < values.size(); ++index) {
            set_number(state, metric_names[index], values[index]);
        }
        break;
    }
    case EventType::InputDevice:
        lua_pushstring(state, input_device_names[static_cast<std::size_t>(event.device)]);
        lua_setfield(state, -2, "device");
        break;
    case EventType::InputCaptured: {
        const std::string binding = input::binding_text(event.captured);
        lua_pushlstring(state, binding.data(), binding.size());
        lua_setfield(state, -2, "binding");
        break;
    }
    case EventType::Backgrounded:
    case EventType::Foregrounded:
    case EventType::GamepadConnected:
    case EventType::GamepadDisconnected:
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

// Run protected: the flush function.
int flush_entry(lua_State *state) {
    auto &impl = *static_cast<RuntimeState *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, impl.flush_ref);
    lua_call(state, 0, 0);
    return 0;
}

// Run protected: the recover function with a rung.
int recover_entry(lua_State *state) {
    auto &impl = *static_cast<RuntimeState *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, impl.recover_ref);
    lua_pushinteger(state, impl.recovery_rungs.back());
    lua_call(state, 1, 0);
    return 0;
}

struct ReportCall {
    RuntimeState &impl;
    std::string_view reason;
    const script::ScriptError *error; // may be null
    std::string name;                 // what the function returned; empty when nothing was written
};

// Run protected: the report function with a reason and the error, keeping the name it returns.
int report_entry(lua_State *state) {
    auto &call = *static_cast<ReportCall *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, call.impl.report_ref);
    lua_pushlstring(state, call.reason.data(), call.reason.size());
    int argument_count = 1;
    if (call.error != nullptr) {
        for (const std::string *text :
             {&call.error->label, &call.error->message, &call.error->traceback}) {
            lua_pushlstring(state, text->data(), text->size());
            ++argument_count;
        }
    }
    lua_call(state, argument_count, 1);
    if (const char *name = lua_tostring(state, -1)) {
        call.name = name;
    }
    return 0;
}

// Has the script write a report; see GameRuntime::save_report().
std::optional<SavedReport> script_report(RuntimeState &impl, std::string_view reason,
                                         const script::ScriptError *error) {
    if (impl.report_ref == LUA_NOREF) {
        SDL_Log("game: the script cannot write a report");
        return std::nullopt;
    }
    ReportCall call{impl, reason, error, {}};
    lua_State *state = script::ScriptHostAccess::state(impl.script);
    lua_pushcfunction(state, report_entry);
    lua_pushlightuserdata(state, &call);
    if (script::ScriptHostAccess::call(impl.script, "report", 1)) {
        ++impl.errors_handled; // this one only, as others may be waiting for the frame's end
        return std::nullopt;
    }
    if (call.name.empty() || !impl.storage) {
        SDL_Log("game: the report was not written");
        return std::nullopt;
    }
    std::string path = impl.storage->path(call.name);
    return SavedReport{std::move(call.name), std::move(path)};
}

// Writes a report of the game in the black box, without the script. Nothing, having logged why, when
// the box holds none or the file was not written.
std::optional<SavedReport> engine_report(RuntimeState &impl, std::string_view reason,
                                         const script::ScriptError *error) {
    if (!impl.black_box.complete()) {
        SDL_Log("game: there is no game to report");
        return std::nullopt;
    }
    storage::Storage *files = impl.open_storage();
    if (files == nullptr) {
        return std::nullopt;
    }
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    const std::int64_t seconds = SDL_NS_TO_SECONDS(now);
    std::string name = fresh_report_name(*files, seconds);
    const std::vector<std::string> log =
        impl.options.log_tail != nullptr ? impl.options.log_tail->lines() : std::vector<std::string>();
    const BlackBoxReport about{impl.setup, reason, impl.script_hash, error, log, seconds};
    if (!files->write(name, black_box_report(impl.black_box, about))) {
        return std::nullopt;
    }
    std::string path = files->path(name);
    return SavedReport{std::move(name), std::move(path)};
}

// Saves what the last rung leaves behind, about the error that led to it.
void save_final_report(RuntimeState &impl) {
    constexpr std::string_view reason = "gave-up";
    const std::optional<script::ScriptError> error = impl.script.last_error(); // a copy: the script may fail again
    const script::ScriptError *about = error ? &*error : nullptr;
    impl.final_report = script_report(impl, reason, about);
    if (!impl.final_report) {
        impl.final_report = engine_report(impl, reason, about);
    }
    if (impl.final_report) {
        SDL_PathInfo info{};
        SDL_GetPathInfo(impl.final_report->path.c_str(), &info);
        SDL_Log("game: report saved %s (%llu bytes)", impl.final_report->name.c_str(),
                static_cast<unsigned long long>(info.size));
    }
}

void give_up(RuntimeState &impl) {
    impl.recovery_rungs.push_back(static_cast<int>(RecoveryRung::GiveUp));
    impl.failed = true;
    SDL_Log("game: the script cannot go on");
}

void recover(RuntimeState &impl) {
    const RecoveryRung rung = impl.ladder.climb();
    if (rung == RecoveryRung::GiveUp) {
        if (!impl.options.pause_on_error) {
            save_final_report(impl);
        }
        give_up(impl);
        return;
    }
    impl.recovery_rungs.push_back(static_cast<int>(rung));
    SDL_Log("game: recovering from a script error, rung %d", static_cast<int>(rung));
    if (impl.recover_ref != LUA_NOREF) {
        lua_State *state = script::ScriptHostAccess::state(impl.script);
        lua_pushcfunction(state, recover_entry);
        lua_pushlightuserdata(state, &impl);
        script::ScriptHostAccess::call(impl.script, "recover", 1);
    }
}

// Deals once with however many errors the frame had. One raised by the recovery itself is left for
// the next frame, which climbs.
void follow_errors(RuntimeState &impl) {
    impl.ladder.advance(impl.batch_delta);
    if (impl.script.error_count() == impl.errors_handled) {
        return;
    }
    impl.errors_handled = impl.script.error_count();
    if (impl.options.pause_on_error) {
        impl.held_by_error = true;
        ++impl.error_holds;
        update_debug_pause(impl);
        return;
    }
    recover(impl);
}

// Whether an event that arrives while an error holds the game still matters after it: what the
// player pressed does not, but how things stand and what was let go does.
bool outlives_hold(const QueuedEvent &event) {
    switch (event.type) {
    case EventType::ActionPressed:
    case EventType::PointerDown:
    case EventType::PointerMove:
    case EventType::UiPress:
    case EventType::UiClick:
    case EventType::UiDragStart:
    case EventType::UiDrag:
    case EventType::UiOutside:
    case EventType::UiNavigate:
    case EventType::UiConfirm:
    case EventType::UiCancel:
        return false;
    default:
        return true;
    }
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

void set_pointer_position(const RuntimeState &impl, QueuedEvent &event, view::Vec2 pixel) {
    event.screen = impl.tree.window_to_view(view::ViewRoot::Screen, pixel);
    event.world = impl.tree.window_to_view(view::ViewRoot::World, pixel);
}

bool is_ui_event(const QueuedEvent &event) { return event.type >= EventType::UiPress; }

// Moves what the router reported since the last call into the script's queue.
void queue_ui_events(RuntimeState &impl) {
    for (const view::UiEvent &routed : impl.ui.events()) {
        QueuedEvent event;
        event.type = static_cast<EventType>(static_cast<std::uint8_t>(EventType::UiPress) +
                                            static_cast<std::uint8_t>(routed.type));
        event.node = routed.node;
        event.pointer_id = routed.pointer_id;
        event.touch = routed.is_touch;
        event.direction = routed.direction;
        set_pointer_position(impl, event, routed.pixel);
        impl.events.push_back(event);
    }
    impl.ui.clear_events();
}

// Hands an action of the `ui` context to the router; false for any other action.
bool route_ui_action(RuntimeState &impl, input::ActionId action, bool pressed) {
    const auto found = std::find(impl.ui_actions.begin(), impl.ui_actions.end(), action);
    if (found == impl.ui_actions.end()) {
        return false;
    }
    const auto index = static_cast<std::size_t>(found - impl.ui_actions.begin());
    if (index < direction_names.size()) {
        impl.ui.navigate(static_cast<view::UiDirection>(index), pressed);
    } else if (pressed && ui_action_names[index] == "ui.confirm") {
        impl.ui.confirm();
    } else if (pressed) {
        impl.ui.cancel();
    }
    return true;
}

input::ActionMap build_action_map(const RuntimeState &impl) {
    input::ActionMap map = input::default_action_map();
    for (const GameBinding &binding : impl.bindings) {
        map.bind({binding.action, binding.source.source, binding.source.code, binding.context});
    }
    for (const input::Binding &binding : ui_bindings) {
        map.bind(binding);
    }
    return map;
}

} // namespace

storage::Storage *RuntimeState::open_storage() {
    if (!storage_opened) {
        storage_opened = true;
        const std::string folder = storage_folder();
        if (folder.empty()) {
            SDL_Log("game: there is no storage folder, so nothing is kept");
        } else {
            storage.emplace(folder);
        }
    }
    return storage ? &*storage : nullptr;
}

void RuntimeState::watch_for_crashes() {
    const std::string folder = storage_folder();
    if (folder.empty()) {
        return;
    }
    if (has_crash_file(folder)) {
        crash_report = report_last_crash(*open_storage());
    }
    crash_record.start(setup, script_hash, folder);
}

void update_debug_pause(RuntimeState &impl) {
    if (impl.held_by_error || impl.held_by_tools) {
        impl.clock.pause(PauseReason::Debug);
    } else {
        impl.clock.resume(PauseReason::Debug);
    }
}

void apply_bindings(RuntimeState &impl) {
    input::ActionMap map = build_action_map(impl);
    impl.action_names.clear();
    for (std::size_t id = 0; id < map.action_count(); ++id) {
        impl.action_names.emplace_back(map.name(static_cast<input::ActionId>(id)));
    }
    impl.held_actions.assign(map.action_count(), false);
    for (std::size_t index = 0; index < ui_action_names.size(); ++index) {
        impl.ui_actions[index] = map.find(ui_action_names[index]);
    }
    if (impl.input != nullptr && !impl.loading) {
        impl.input->set_action_map(std::move(map));
    }
}

void apply_contexts(RuntimeState &impl) {
    if (impl.input != nullptr && !impl.loading) {
        const std::vector<std::string_view> names(impl.contexts.begin(), impl.contexts.end());
        impl.input->set_active_contexts(names);
    }
}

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
    apply_bindings(*impl_);
#ifndef NDEBUG
    // the typings must name exactly what is registered, or scripts call into nothing
    for (const std::string &name : undeclared_natives()) {
        SDL_Log("game: cogs_native.%s is registered but no native.d.ts declares it",
                name.c_str());
    }
    for (const std::string &name : missing_natives()) {
        SDL_Log("game: a native.d.ts declares cogs_native.%s but nothing registers it",
                name.c_str());
    }
#endif
}

GameRuntime::~GameRuntime() {
    for (assets::AssetScope scope : impl_->created_scopes) {
        impl_->assets.release_scope(scope);
    }
}

void GameRuntime::connect_input(input::Input &input) {
    impl_->input = &input;
    if (impl_->setup.started) {
        apply_bindings(*impl_);
        apply_contexts(*impl_);
    }
}

input::Input *GameRuntime::connected_input() const { return impl_->input; }

bool GameRuntime::load(std::string_view source, std::string_view chunk_name,
                       std::optional<script::SourceMap> map) {
    impl_->script.set_source_map(std::move(map));
    impl_->announced_metrics = impl_->tree.metrics(); // startGame can read them
    impl_->script_hash = storage::checksum(source);
    impl_->loading = true;
    bool loaded = impl_->script.load(source, chunk_name).ok();
    impl_->loading = false;
    impl_->carried_state.reset();
    impl_->carried_source = nullptr;
    if (loaded && !impl_->setup.started) {
        impl_->script.report_error(
            {"load " + std::string(chunk_name), "the bundle did not call startGame", ""});
    }
    if (!loaded || !impl_->setup.started) {
        give_up(*impl_);
        return false;
    }
    if (impl_->input != nullptr) {
        impl_->input->cancel_capture(); // a replaced script's
    }
    apply_bindings(*impl_);
    apply_contexts(*impl_);
    return true;
}

bool GameRuntime::load_file(const std::string &bundle_path) {
    std::optional<std::string> source = read_file(bundle_path);
    if (!source) {
        impl_->script.report_error(
            {"load " + bundle_path, std::string("cannot read the bundle: ") + SDL_GetError(), ""});
        give_up(*impl_);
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

std::string GameRuntime::storage_folder() const { return impl_->storage_folder(); }

const std::string &GameRuntime::script_hash() const { return impl_->script_hash; }

std::optional<std::string> GameRuntime::save_state() {
    RuntimeState &impl = *impl_;
    if (impl.save_ref == LUA_NOREF) {
        impl.script.report_error({"save", "the script registered no save function", ""});
        impl.errors_handled = impl.script.error_count();
        return std::nullopt;
    }
    lua_State *state = script::ScriptHostAccess::state(impl.script);
    lua_pushcfunction(state, save_entry);
    lua_pushlightuserdata(state, &impl);
    if (script::ScriptHostAccess::call(impl.script, "save", 1)) {
        impl.errors_handled = impl.script.error_count(); // the caller's to report; the game is fine
        return std::nullopt;
    }
    return std::move(impl.saved_text);
}

std::optional<SavedReport> GameRuntime::save_report(std::string_view reason,
                                                    const script::ScriptError *error) {
    return script_report(*impl_, reason, error);
}

void GameRuntime::carry_state(std::string text) { impl_->carried_state = std::move(text); }

void GameRuntime::carry_state_from(std::function<std::optional<std::string>()> source) {
    impl_->carried_source = std::move(source);
}

void GameRuntime::continue_from(GameRuntime &previous) {
    RuntimeState &impl = *impl_;
    RuntimeState &old = *previous.impl_;
    bool menu = impl.clock.paused_for(PauseReason::Menu);
    impl.clock.continue_from(old.clock);
    impl.held_by_tools = old.held_by_tools;
    update_debug_pause(impl);
    impl.recovery_rungs = old.recovery_rungs;
    impl.error_holds = old.error_holds;
    if (menu) {
        impl.clock.pause(PauseReason::Menu);
    } else {
        impl.clock.resume(PauseReason::Menu);
    }
    impl.backgrounded = old.backgrounded;
    std::erase_if(old.events, is_ui_event); // they name the old tree's nodes
    impl.events.insert(impl.events.begin(), old.events.begin(), old.events.end());
    old.events.clear();
}

void GameRuntime::share_assets(assets::AssetScope into) {
    for (assets::AssetScope scope : impl_->created_scopes) {
        impl_->assets.share_scope(scope, into);
    }
}

input::ActionMap GameRuntime::action_map() const { return build_action_map(*impl_); }

bool GameRuntime::claims_pointer(input::PointerPosition position) {
    return impl_->ui.claims({position.x, position.y});
}

void GameRuntime::queue_input(const input::InputFrame &frame) {
    queue_metrics_change(*impl_);
    impl_->ui.set_focus_visible(!frame.pointer_used_last());
    impl_->ui.refresh();
    queue_ui_events(*impl_);
    for (std::size_t id = 0; id < impl_->held_actions.size(); ++id) {
        impl_->held_actions[id] = frame.held(static_cast<input::ActionId>(id));
    }
    std::span<const input::PointerEvent> pointers = frame.pointer_events();
    for (const input::InputEvent &input_event : frame.events()) {
        QueuedEvent event;
        if (input_event.kind == input::InputEvent::Kind::ActionPressed ||
            input_event.kind == input::InputEvent::Kind::ActionReleased) {
            if (route_ui_action(*impl_, input_event.action,
                                input_event.kind == input::InputEvent::Kind::ActionPressed)) {
                queue_ui_events(*impl_);
                continue;
            }
            event.type = input_event.kind == input::InputEvent::Kind::ActionPressed
                             ? EventType::ActionPressed
                             : EventType::ActionReleased;
            event.action = input_event.action;
        } else if (input_event.kind == input::InputEvent::Kind::Pointer &&
                   input_event.pointer < pointers.size()) {
            const input::PointerEvent &pointer = pointers[input_event.pointer];
            const bool routed = impl_->ui.pointer(pointer);
            queue_ui_events(*impl_);
            if (routed) {
                continue;
            }
            constexpr std::array<EventType, 3> pointer_types = {
                EventType::PointerDown, EventType::PointerMove, EventType::PointerUp};
            event.type = pointer_types[static_cast<std::size_t>(pointer.kind)];
            event.pointer_id = pointer.id;
            event.touch = pointer.is_touch;
            set_pointer_position(*impl_, event, {pointer.position.x, pointer.position.y});
        } else if (input_event.kind == input::InputEvent::Kind::DeviceChanged) {
            event.type = EventType::InputDevice;
            event.device = input_event.device;
        } else if (input_event.kind == input::InputEvent::Kind::Captured) {
            event.type = EventType::InputCaptured;
            event.captured = input_event.captured;
        } else if (input_event.kind == input::InputEvent::Kind::GamepadConnected) {
            event.type = EventType::GamepadConnected;
        } else if (input_event.kind == input::InputEvent::Kind::GamepadDisconnected) {
            event.type = EventType::GamepadDisconnected;
        } else {
            continue;
        }
        impl_->events.push_back(event);
    }
    // a direction whose context was switched off lets go without a released event
    for (std::size_t index = 0; index < direction_names.size(); ++index) {
        if (!frame.held(impl_->ui_actions[index])) {
            impl_->ui.navigate(static_cast<view::UiDirection>(index), false);
        }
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
    if (backgrounded) {
        flush_files();
    }
}

void GameRuntime::flush_files() {
    RuntimeState &impl = *impl_;
    if (impl.flush_ref == LUA_NOREF) {
        return;
    }
    lua_State *state = script::ScriptHostAccess::state(impl.script);
    lua_pushcfunction(state, flush_entry);
    lua_pushlightuserdata(state, &impl);
    script::ScriptHostAccess::call(impl.script, "flush", 1);
}

FrameReport GameRuntime::frame(std::uint64_t real_delta_ns) {
    RuntimeState &impl = *impl_;
#if COGS_DEBUG_HOST
    for (auto &[group, calls] : impl.native_calls) {
        calls = 0;
    }
#endif
    if (impl.failed) {
        impl.events.clear();
        return {};
    }
    if (impl.held_by_error) {
        std::erase_if(impl.events, [](const QueuedEvent &event) { return !outlives_hold(event); });
        return {};
    }
    queue_metrics_change(impl);
    StepResult step = impl.clock.advance(real_delta_ns);
    bool real_time = impl.setup.tick_rate > 0;
    FrameReport report;
    report.ticks = real_time ? step.ticks : 0;
    impl.ticks_handed += report.ticks;
    impl.batch_ticks = report.ticks;
    impl.batch_alpha = real_time ? step.alpha : 0.0;
    impl.batch_delta = static_cast<double>(real_delta_ns) / nanoseconds_per_second;
    // under the tools' hold tweens move with the ticks stepped, so that each step can be looked at
    const double tween_delta =
        impl.held_by_tools ? step.ticks * impl.clock.tick_seconds() : impl.batch_delta;
    impl.tweens.update(impl.tree, static_cast<float>(tween_delta));
    impl.ui.update(static_cast<float>(impl.batch_delta));
    queue_ui_events(impl);
    if (impl.frame_ref != LUA_NOREF) {
        lua_State *state = script::ScriptHostAccess::state(impl.script);
        lua_pushcfunction(state, frame_entry);
        lua_pushlightuserdata(state, &impl);
        script::ScriptHostAccess::call(impl.script, "frame", 1);
        report.called = true;
    }
    impl.events.clear();
    follow_errors(impl); // before the modules, which lay out what it rebuilds
    for (const auto &module : impl.modules) {
        module->after_script(impl.tree, impl.assets);
    }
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

const std::optional<script::ScriptError> &GameRuntime::last_error() const {
    return impl_->script.last_error();
}

bool GameRuntime::held_by_error() const { return impl_->held_by_error; }

void GameRuntime::resume_from_error() {
    if (!impl_->held_by_error) {
        return;
    }
    impl_->held_by_error = false;
    update_debug_pause(*impl_);
    recover(*impl_);
}

bool GameRuntime::held_by_tools() const { return impl_->held_by_tools; }

void GameRuntime::hold_for_tools(bool held) {
    impl_->held_by_tools = held;
    update_debug_pause(*impl_);
}

const std::optional<SavedReport> &GameRuntime::final_report() const { return impl_->final_report; }
bool GameRuntime::failed() const { return impl_->failed; }
const std::vector<int> &GameRuntime::recovery_rungs() const { return impl_->recovery_rungs; }
std::uint64_t GameRuntime::error_holds() const { return impl_->error_holds; }
const std::vector<std::string> &GameRuntime::scene_stack() const { return impl_->scene_stack; }
bool GameRuntime::quit_requested() const { return impl_->quit_requested; }

std::optional<bool> GameRuntime::take_fullscreen_request() {
    return std::exchange(impl_->fullscreen_request, std::nullopt);
}

std::vector<std::string> GameRuntime::undeclared_natives() {
    const std::vector<std::string_view> declared = declared_natives(*impl_);
    std::vector<std::string> names;
    for (std::string &name : registered_natives(script::ScriptHostAccess::state(impl_->script))) {
        if (std::find(declared.begin(), declared.end(), name) == declared.end()) {
            names.push_back(std::move(name));
        }
    }
    return names;
}

std::vector<std::string> GameRuntime::missing_natives() {
    std::vector<std::string> registered =
        registered_natives(script::ScriptHostAccess::state(impl_->script));
    std::vector<std::string> names;
    for (std::string_view name : declared_natives(*impl_)) {
        if (std::find(registered.begin(), registered.end(), name) == registered.end()) {
            names.emplace_back(name);
        }
    }
    return names;
}

#if COGS_DEBUG_HOST
const std::map<std::string, std::uint32_t> &GameRuntime::native_calls() const {
    return impl_->native_calls;
}

// one, not all of them, as the rules may have failed too in the same call
void GameRuntime::excuse_error() { ++impl_->errors_handled; }
#endif

} // namespace cogs::game
