#pragma once

#include "cogs/core/arena.h"
#include "cogs/core/time.h"
#include "cogs/input/input.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct SDL_Window;
union SDL_Event;

namespace cogs {

// Launch flags shared by every Cogs app.
struct CommandLine {
    std::uint64_t frames = 0;         // --frames N; 0 when absent
    bool exit = false;                // --exit: quit with code 0 once `frames` iterations have run
    bool software = false;            // --software: render on a CPU adapter, eg WARP
    std::string capture_path;         // --capture FILE: write the last frame there as PNG
    bool debug = false;          // --debug: turns debug on in a build that has it off until asked
    bool no_error_pause = false; // --no-error-pause: a debug build recovers from script errors itself
    std::string scene;                // --scene NAME: which scene an app with several starts in
    std::string simulate_path;        // --simulate FILE: an input script, see input_script.h
    // --frame-ms N: every frame advances by this much instead of the real time it took, so a run
    // ticks the same on any machine; 0 when absent
    std::uint64_t frame_ms = 0;
    int width = 0;                    // --size WxH: the window's size in points; 0 when absent
    int height = 0;
    float display_scale = 0.0f;       // --display-scale S: in place of the system's; 0 when absent
    // --safe-area L,T,R,B: points from each window edge, in place of the system's insets
    std::optional<std::array<float, 4>> safe_area;
    std::string storage_dir; // --storage DIR: where a game keeps its files, not the player's folder
    // +COMMAND ARGUMENT...: lines for App::command() on the first frame, each ending at the next
    // argument that starts with + or --. --overlay is one too, `show perf`.
    std::vector<std::string> startup_commands;
    std::string replay_path; // --replay FILE: a saved report for development tools to play
    bool resume = false;     // --resume: development tools carry on from where the last run ended
    std::vector<std::string> ignored; // arguments Cogs does not know, eg a platform's own
    std::string error;                // empty when the arguments parsed

    // Iterations after which the app quits (1 for a bare --exit), or 0 to run until closed.
    std::uint64_t exit_after_frames() const;
};

// argv[0] is the program and is skipped.
CommandLine parse_command_line(int argc, const char *const *argv);

// `word` as one word of a command line: in double quotes if it needs them, with \" and \\ inside
// for " and \.
std::string quote_command_word(std::string_view word);

struct AppConfig {
    std::string title = "Cogs";
    int width = 1280;
    int height = 720;
    std::uint32_t tick_rate = 60;                         // fixed simulation ticks per second
    std::uint32_t max_ticks_per_frame = 8;                // catch-up cap; a longer stall drops time
    std::size_t frame_arena_bytes = std::size_t{1} << 20; // more falls back to the heap, counted
    input::ActionMap actions = input::default_action_map(); // ids via App::action_map()
    // Close the input batch every frame and hand it to App::frame(), not only on frames that tick,
    // eg for a game that keeps its own clock and reads input while paused.
    bool input_every_frame = false;
    CommandLine command_line; // filled in by the host before init()
};

enum class AppResult { Continue, Success, Failure };

// One per executable, driven by SDL's main callbacks through COGS_APP_MAIN in app_main.h.
// The host creates the window from config() before init() and destroys it after quit().
// Each frame resets frame_arena(), runs tick() zero or more times at the fixed rate, then
// render(alpha) once. Input since the last tick arrives as one batch, input(), seen by one tick.
// With AppConfig::input_every_frame the batch closes every frame instead and frame() sees it,
// before any tick; ticks then see held states only.
class App {
  public:
    explicit App(AppConfig config)
        : config_(std::move(config)), stepper_(config_.tick_rate, config_.max_ticks_per_frame),
          frame_arena_(config_.frame_arena_bytes) {}
    virtual ~App() = default;
    App(const App &) = delete;
    App &operator=(const App &) = delete;

    virtual AppResult init() { return AppResult::Continue; }
    // Called first for every event: true when something drawn over the game, eg a debug
    // window, takes it, so input() never sees it. event() is still called.
    virtual bool claims_input(const SDL_Event & /*event*/) { return false; }
    // A command line: those given at launch, before the first frame, then --simulate's. The default
    // logs that there is nothing here to run it.
    virtual void command(std::string_view line);
    // The default quits when the platform asks to, eg the last window closing.
    virtual AppResult event(const SDL_Event &event);
    virtual void tick() {} // advance the simulation by tick_seconds(), reading input()
    // Only with AppConfig::input_every_frame: once a frame, before the ticks, with this frame's
    // input() and its unscaled real time.
    virtual void frame(std::uint64_t /*real_delta_ns*/) {}
    // alpha in [0, 1) is how far real time is past the last tick, for interpolating the view
    virtual void render(double /*alpha*/) {}
    virtual void quit() {}

    const AppConfig &config() const { return config_; }
    SDL_Window *window() const { return window_; }
    double tick_seconds() const { return stepper_.tick_seconds(); }
    const StepResult &last_step() const { return last_step_; }
    const Clock &clock() const { return clock_; }      // started when init() returns
    FrameArena &frame_arena() { return frame_arena_; } // memory for this frame only, core category
    // In tick(): edges and pointer events since the previous tick, which only the first tick of a
    // frame sees; later ticks and render() see held states only.
    const input::InputFrame &input() const { return input_frame_; }
    const input::ActionMap &action_map() const { return input_.action_map(); } // from config()
    // Replaces the actions, eg once a script has bound its own; held actions release, without
    // edges, and input() is empty until the next batch closes.
    void set_action_map(input::ActionMap map);
    // For active contexts, capture, the device used last and labels; the host feeds it events.
    input::Input &input_source() { return input_; }
    // The host quits after this frame, with success unless `result` is Failure.
    void request_quit(AppResult result = AppResult::Success) {
        quit_requested_ = true;
        quit_failed_ = quit_failed_ || result == AppResult::Failure;
    }

    // What the host reports when the app quits in the ordinary way, eg its window is closed or its
    // frames have run: Failure for an app that is only still open to say it failed.
    void set_quit_result(AppResult result) { quit_result_ = result; }

  private:
    friend struct AppHost;

    void iterate();
    void update_pointer_space();

    AppConfig config_;
    SDL_Window *window_ = nullptr;
    Clock clock_;
    FixedStepper stepper_;
    StepResult last_step_;
    FrameArena frame_arena_;
    input::Input input_{config_.actions};
    input::InputFrame input_frame_;
    bool quit_requested_ = false;
    bool quit_failed_ = false;
    AppResult quit_result_ = AppResult::Success;
};

} // namespace cogs
