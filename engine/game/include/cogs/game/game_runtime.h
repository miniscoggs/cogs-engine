#pragma once

#include "cogs/assets/assets.h"
#include "cogs/audio/audio.h"
#include "cogs/core/game_clock.h"
#include "cogs/core/log_tail.h"
#include "cogs/game/runtime_module.h"
#include "cogs/input/input.h"
#include "cogs/script/script_host.h"
#include "cogs/view/tweens.h"
#include "cogs/view/view_tree.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::game {

#ifdef NDEBUG
inline constexpr bool strict_handles_by_default = false;
#else
inline constexpr bool strict_handles_by_default = true;
#endif

struct GameRuntimeOptions {
    // How a native treats a wrong or stale handle: true raises a script error naming the
    // function, false logs once per function and does nothing. Debug builds are strict.
    bool strict_handles = strict_handles_by_default;
    std::uint64_t collect_budget_ns = 1'000'000; // the garbage collector's share of each frame
    std::uint32_t max_ticks_per_frame = 8;
    // Where the script's storage natives keep the game's files. With neither, nothing is read or
    // kept, so a test touches no folder unless it names one.
    std::string storage_dir;
    bool use_player_folder = false; // without a storage_dir, storage::player_folder(setup().id)
    // What app_supports answers: whether the player can be offered fullscreen, and a way to quit.
    bool supports_fullscreen = false;
    bool supports_quit = false;
    // Development: after a script error, stand still until resume_from_error() and only then recover.
    bool pause_on_error = false;
    const LogTail *log_tail = nullptr; // whose lines go into a report the script could not write
    std::vector<RuntimeModuleFactory> modules; // eg ui::make_ui_module; each runtime makes its own
};

// What startGame asked for while the bundle loaded.
struct GameSetup {
    bool started = false; // startGame ran and gave a frame function
    std::string id; // names the player's folder for the game, eg "cog-catcher"
    std::string version = "0.0.0"; // the game's
    std::string title;
    view::Vec2 design_size{1280.0f, 720.0f};
    std::uint32_t tick_rate = 0; // 0 for a turn-based game, which has no clock
    std::int64_t state_version = 0; // of the shape of the rules' state
};

struct RuntimeState; // private to engine/game

// What one frame() did.
struct FrameReport {
    std::uint32_t ticks = 0; // ticks handed to the script
    bool called = false;     // the script's frame function ran, whether or not it failed
};

// A report file, by its storage name and where it is on disk.
struct SavedReport {
    std::string name;
    std::string path;
};

// A game's script with the engine services it drives: a ScriptHost whose cogs_native table holds
// the node, tween, asset, audio, clock, input, storage, app and debug functions packages/engine
// wraps, the view tree and tweens they change, the game clock, and any optional modules. Assets and audio belong to the caller, so
// tests can run all of it without a window or GPU; drawing the tree is the caller's too.
//
// Each frame the caller queues input and window events, then calls frame(), which advances the
// clock and tweens and calls the script's frame function once with everything in one table.
// Handles cross into Lua as integers that also carry their kind, so a node handle given where a
// texture is wanted is caught.
class GameRuntime {
  public:
    GameRuntime(assets::Assets &assets, audio::Audio &audio,
                const GameRuntimeOptions &options = {});
    ~GameRuntime(); // also releases the asset scopes its script created and did not release
    GameRuntime(const GameRuntime &) = delete;
    GameRuntime &operator=(const GameRuntime &) = delete;

    // The input the script's bindings, contexts and captures go to, and labels and the device in
    // use are read from; it must outlive the runtime's use. Connect it before load(), which hands
    // it what the script set up only once the script has started, so a failed one changes nothing.
    void connect_input(input::Input &input);
    input::Input *connected_input() const; // null without one

    // Runs a bundle, which is expected to call startGame. False, having logged, when it failed
    // to load or did not start a game; the runtime has then failed().
    bool load(std::string_view source, std::string_view chunk_name,
              std::optional<script::SourceMap> map = std::nullopt);
    // Reads `bundle_path` and, when there is one, its .map beside it; sources in the map resolve
    // against the bundle's directory.
    bool load_file(const std::string &bundle_path);

    const GameSetup &setup() const;
    const GameRuntimeOptions &options() const;
    // Where the game's files are, once startGame has named it; empty when it keeps none.
    std::string storage_folder() const;
    const std::string &script_hash() const; // storage::checksum of the bundle's text

    // Hot reload, as engine/dev drives it: the old runtime saves the game, a new one takes the text
    // through carry_state() before load(), then continue_from() the old one.
    //
    // The game as plain-data text from the save function startGame registered, called protected;
    // nothing, having logged, when there is none or it failed.
    std::optional<std::string> save_state();
    // Hands text from save_state() to the next load(), for startGame to restore from.
    void carry_state(std::string text);
    // The same for text that can only be found once the script has named the game: the next load()
    // calls `source` when startGame asks, with setup() and storage_folder() known. Nothing from it
    // starts the game afresh. carry_state() goes before it.
    void carry_state_from(std::function<std::optional<std::string>()> source);
    // Has the script write a report of the game, from which it can be played again, into its storage
    // folder; `error` is the one the report is about, if any. Nothing, having logged why, when there
    // is no such function, it failed or the file was not written. Its own error neither holds nor
    // recovers the game.
    std::optional<SavedReport> save_report(std::string_view reason,
                                           const script::ScriptError *error = nullptr);
    // Takes over the previous runtime's clock (keeping this one's menu pause, which its scenes
    // hold, and ending an error's hold but not the tools'), its background state and the events it
    // had queued.
    void continue_from(GameRuntime &previous);
    // Adds to `into` a reference to every asset held by the scopes this runtime's script created.
    void share_assets(assets::AssetScope into);
    // input::default_action_map() with the game's bindings and the engine's `ui` context added: the
    // map whose ids queue_input() expects, which a connected input is given.
    input::ActionMap action_map() const;

    // Whether the UI would take a press at a window pixel. Give it to Input::set_pointer_claim(),
    // or such a press also drives the actions bound to the mouse and touch.
    bool claims_pointer(input::PointerPosition position);
    // Queues the frame's input events, in arrival order, with pointers in both roots'
    // coordinates by the tree's metrics. What the UI takes (see view::UiRouter) becomes ui events. Set those first (tree().set_metrics(), also before
    // load()): when they changed since the last call or frame, a resize event is queued.
    void queue_input(const input::InputFrame &frame);
    // Holds or lifts the clock's Background pause reason, queueing the event when it changes. Going
    // to the background also calls flush_files() at once, as there may be no further frame.
    void set_backgrounded(bool backgrounded);

    // Has the script write what it has not yet saved, protected; call it before the app closes.
    void flush_files();

    // Advances the clock and tweens by real_delta_ns, calls the script's frame function with the
    // queued events and then each module, and steps the garbage collector within its budget.
    FrameReport frame(std::uint64_t real_delta_ns);

    view::ViewTree &tree();
    view::Tweens &tweens();
    GameClock &clock();
    script::ScriptHost &script();

    std::size_t node_count() const; // live nodes, the two roots not counted
    std::uint64_t error_count() const;
    const std::optional<script::ScriptError> &last_error() const;

    // After a frame with a script error the runtime recovers by the next rung of its ErrorLadder,
    // the script doing what the rung says. With pause_on_error it first holds: the clock's Debug
    // reason is set, and frame() neither calls the script nor hands it later the presses it missed.
    bool held_by_error() const;
    void resume_from_error(); // ends the hold and recovers; nothing when not held
    // The Debug reason's other holder: development tools and a script's clock.pause("debug"). The
    // script is still called, as in any pause, but tweens move only by the ticks stepped. The reason
    // is lifted once neither holds it.
    bool held_by_tools() const;
    void hold_for_tools(bool held);
    // The report saved as the last rung was reached, by the script or, when that failed, from the
    // engine's own copy of the game (black_box.h). With pause_on_error none is: the error was shown.
    const std::optional<SavedReport> &final_report() const;
    // Past recovery: the last rung was reached, or load() failed. The script is not called again.
    bool failed() const;
    const std::vector<int> &recovery_rungs() const; // every rung used, in order, reloads included
    std::uint64_t error_holds() const;              // how often an error held the game
    const std::vector<std::string> &scene_stack() const; // as the script last reported it
    bool quit_requested() const;
    // Whether the script last asked for fullscreen or a window; nothing when it has not since the
    // last call.
    std::optional<bool> take_fullscreen_request();

    // The natives registered in cogs_native that native.d.ts and the modules' typings do not
    // declare, and those they declare that are not registered. A debug build logs both when the runtime starts.
    std::vector<std::string> undeclared_natives();
    std::vector<std::string> missing_natives();

#if COGS_DEBUG_HOST
    // How many natives the script has called since the last frame() began, by group: the name up
    // to its first underscore, eg `node`. Not counted: log and guard, which are the ScriptHost's.
    const std::map<std::string, std::uint32_t> &native_calls() const;

    // After a call into the script that was not the game's own, eg a console command, has failed:
    // the error stays logged and counted, but the next frame neither holds for it nor recovers.
    void excuse_error();
#endif

  private:
    std::unique_ptr<RuntimeState> impl_;
};

} // namespace cogs::game
