#pragma once

// Private to engine/game: the state behind a GameRuntime, shared by the runtime and its natives.

#include "cogs/game/black_box.h"
#include "cogs/game/crash_record.h"
#include "cogs/game/error_ladder.h"
#include "cogs/game/game_runtime.h"
#include "cogs/storage/storage.h"
#include "cogs/view/ui_router.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

struct lua_State;

namespace cogs::game {

// What a packed handle names, kept in bits 24 to 31 of the integer a script sees.
enum class HandleKind : std::uint8_t { Null, Node, Tween, Texture, Font, Sound, Scope, Voice };

inline constexpr std::uint64_t packed_index_mask = 0xFFFFFF; // a slot index takes 24 bits

// A handle's value as a script sees it: the generation in the high half, then the kind, then the
// slot index, which must fit packed_index_mask. Null stays 0.
inline std::int64_t pack_handle(HandleKind kind, std::uint64_t value) {
    if (value == 0) {
        return 0;
    }
    return static_cast<std::int64_t>((value & 0xFFFFFFFF00000000u) |
                                     (static_cast<std::uint64_t>(kind) << 24) |
                                     (value & packed_index_mask));
}

enum class EventType : std::uint8_t {
    ActionPressed,
    ActionReleased,
    PointerDown,
    PointerMove,
    PointerUp,
    Resize,
    Backgrounded,
    Foregrounded,
    InputDevice,
    InputCaptured,
    GamepadConnected,
    GamepadDisconnected,
    // in view::UiEventType's order
    UiPress,
    UiRelease,
    UiClick,
    UiEnter,
    UiLeave,
    UiDragStart,
    UiDrag,
    UiDragEnd,
    UiOutside,
    UiFocus,
    UiBlur,
    UiNavigate,
    UiConfirm,
    UiCancel,
};

struct QueuedEvent {
    EventType type = EventType::Resize;
    input::ActionId action = input::no_action;
    std::uint32_t pointer_id = 0;
    bool touch = false;
    view::Vec2 screen; // pointer in screen-root coordinates
    view::Vec2 world;  // pointer in world coordinates
    view::NodeHandle node; // for the Ui types; null when nothing holds the focus
    view::UiDirection direction = view::UiDirection::Up; // for UiNavigate
    input::InputDevice device = input::InputDevice::KeyboardMouse; // for InputDevice
    input::BindingSource captured = {};                            // for InputCaptured
};

// One binding the script gave through input_set_bindings.
struct GameBinding {
    std::string action;
    std::string context;
    input::BindingSource source;
};

// by input::InputDevice, as scripts name them
inline constexpr std::array<const char *, 3> input_device_names = {"keyboard", "touch",
                                                                   "controller"};

// The actions of the engine's `ui` context, in view::UiDirection's order and then the other two.
// They reach a script as Ui events, never as actions, and only the engine binds them.
inline constexpr std::string_view ui_context = "ui";
inline constexpr std::string_view ui_action_prefix = "ui.";
inline constexpr std::array<std::string_view, 6> ui_action_names = {
    "ui.up", "ui.down", "ui.left", "ui.right", "ui.confirm", "ui.cancel",
};

// What a resize event and view_metrics carry, in the order view_metrics returns them.
inline constexpr std::array<const char *, 10> metric_names = {
    "width",   "height",   "pixelWidth", "pixelHeight", "displayScale",
    "uiScale", "safeLeft", "safeTop",    "safeRight",   "safeBottom",
};

// The values metric_names name: the screen and safe insets are in dp.
std::array<double, metric_names.size()> metric_values(const view::ViewTree &tree);

#if COGS_DEBUG_HOST
// What a counted native's closure points to: the function, and its group's count.
struct CountedNative {
    int (*function)(lua_State *) = nullptr;
    std::uint32_t *calls = nullptr;
};
#endif

struct RuntimeState {
    RuntimeState(assets::Assets &assets_in, audio::Audio &audio_in, const GameRuntimeOptions &options_in)
        : assets(assets_in), audio(audio_in), options(options_in),
          clock(60, options_in.max_ticks_per_frame) {
        for (const RuntimeModuleFactory &make_module : options.modules) {
            modules.push_back(make_module());
        }
    }

    std::string storage_folder() const {
        return options.storage_dir.empty() && options.use_player_folder && !setup.id.empty()
                   ? storage::player_folder(setup.id)
                   : options.storage_dir;
    }

    // The game's storage, opened on first use, or null (having logged) when it has no folder. Only
    // once startGame has named the game.
    storage::Storage *open_storage();

    // Once startGame has named the game: makes a report of the last run's crash, if it left one, and
    // has a crash of this run leave the game.
    void watch_for_crashes();

    assets::Assets &assets;
    audio::Audio &audio;
    GameRuntimeOptions options;
    script::ScriptHost script;
    view::ViewTree tree;
    view::UiRouter ui{tree};
    view::Tweens tweens;
    GameClock clock;
    GameSetup setup;
    std::string script_hash; // of the bundle's text, from load()
    std::vector<std::unique_ptr<RuntimeModule>> modules;
    bool loading = false; // inside load(), when startGame may configure the app

    std::optional<storage::Storage> storage; // from open_storage()
    bool storage_opened = false;             // or found to have no folder

    input::Input *input = nullptr;         // from connect_input()
    std::vector<GameBinding> bindings;     // the script's
    std::vector<std::string> contexts;     // those the script has active
    std::vector<std::string> action_names; // by ActionId, from apply_bindings()
    std::vector<bool> held_actions;        // by ActionId, from the last queue_input()
    std::array<input::ActionId, ui_action_names.size()> ui_actions{}; // in ui_action_names' order
    std::vector<QueuedEvent> events;       // for the next frame()
    view::DisplayMetrics announced_metrics; // what the script was last told, or loaded with
    bool backgrounded = false;

    int frame_ref = -2; // LUA_NOREF: the frame function startGame gave
    int save_ref = -2;  // the function startGame gave that saves the game as text
    int flush_ref = -2; // the function startGame gave that writes unsaved files, if any
    int recover_ref = -2; // the function startGame gave that carries out a rung, if any
    int report_ref = -2;  // the function startGame gave that writes a report, if any
    int batch_ref = -2; // the table handed to it every frame, made on first use
    std::uint32_t batch_ticks = 0;
    double batch_alpha = 0.0;
    double batch_delta = 0.0;
    std::uint64_t ticks_handed = 0;

    std::vector<std::string> scene_stack;
    bool quit_requested = false;
    std::optional<bool> fullscreen_request; // until take_fullscreen_request()
    bool collect_full_requested = false; // a full collection replaces this frame's step
    std::unordered_set<std::string> reported_functions; // lenient handles log once per function
    std::vector<assets::AssetScope> created_scopes;      // released when the runtime goes
    std::optional<std::string> carried_state; // from carry_state(), for app_carried_state()
    std::function<std::optional<std::string>()> carried_source; // from carry_state_from()
    std::string saved_text;                   // what the save function last returned

    BlackBox black_box; // the script's game, as it last gave it
    CrashRecord crash_record{black_box, options.log_tail};
    std::optional<std::string> crash_report; // the last run's, until app_crash_report()
    std::optional<SavedReport> final_report;

    ErrorLadder ladder;
    std::vector<int> recovery_rungs;
    std::uint64_t errors_handled = 0; // the script's error count when it was last looked at
    std::uint64_t error_holds = 0;
    bool held_by_error = false; // this and held_by_tools are what holds the clock's Debug reason
    bool held_by_tools = false;
    bool failed = false;

#if COGS_DEBUG_HOST
    std::map<std::string, std::uint32_t> native_calls; // by group, zeroed as each frame begins
    std::deque<CountedNative> counted_natives;         // closures hold pointers into it
#endif
};

// Sets the clock's Debug reason by its two holders; call it when either changes.
void update_debug_pause(RuntimeState &impl);

// Makes impl.bindings or impl.contexts what the connected input uses; while a script loads the
// input is left alone, and load() applies both when it has started.
void apply_bindings(RuntimeState &impl);
void apply_contexts(RuntimeState &impl);

// Registers every native in the global cogs_native table of the runtime's script host.
void register_natives(RuntimeState &impl, lua_State *state);

} // namespace cogs::game
