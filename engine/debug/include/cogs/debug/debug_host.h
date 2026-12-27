#pragma once

#include "cogs/core/time.h"
#include "cogs/debug/commands.h"
#include "cogs/render/render_pass.h"
#include "cogs/render/renderer.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct SDL_Window;
union SDL_Event;

namespace cogs::debug {

class ConsoleState; // see console_state.h

// Where a window was last drawn, in target pixels; all zero while hidden.
struct PanelRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

// What the error panel shows. Plain text, so this library knows nothing of scripts.
struct ErrorReport {
    std::string what; // what was running
    std::string message;
    std::string traceback;
};

// A report file: its name in the game's storage folder and where it is on disk.
struct SavedReport {
    std::string name;
    std::string path;
};

// Writes a report of the running game, about `error` unless that is null; nothing, having logged
// why, when it could not.
using Reporter = std::function<std::optional<SavedReport>(std::string_view reason,
                                                          const ErrorReport *error)>;

struct DebugWindow {
    std::string name;  // unique; what it is shown and hidden by
    std::string title; // on its title bar
    Tier tier = Tier::Display;
    std::function<void()> draw; // its contents: ImGui calls, between the host's Begin and End
    // For a window that places itself: called before Begin for any SetNextWindow calls, and returns
    // its ImGuiWindowFlags. Without one the window can be moved, resized and closed.
    std::function<int()> prepare;
    float width = 420.0f; // when it first opens, unless it places itself
    float height = 300.0f;
};

// A readout small enough to stay up during play, turned on by the `stat` command.
struct DebugStat {
    std::string name;                  // unique, one word
    std::function<std::string()> text; // what it reads now, one short line; asked each frame
};

struct WindowInfo {
    std::string name;
    std::string title;
    Tier tier = Tier::Display;
    bool visible = false;
};

inline constexpr std::string_view error_window = "error";
inline constexpr std::string_view console_window = "console"; // the grave key toggles it

#if COGS_DEBUG_HOST

inline constexpr bool debug_host_built = true;

// Dear ImGui over the engine's renderer, drawing the registered windows and stats that are shown;
// its own are the error panel and the console, opened by the grave key. Other debug libraries add
// theirs, each through its one registration function. Per frame, inside Renderer::begin_frame() /
// end_frame(): begin_frame(app.last_step()), any ImGui calls of the app's own while it returns
// true, then end_frame(renderer.pass()) last, so the windows draw over the scene. One host at a
// time; its ImGui memory counts as MemCategory::ui.
class DebugHost {
  public:
    DebugHost();
    ~DebugHost();
    DebugHost(const DebugHost &) = delete;
    DebugHost &operator=(const DebugHost &) = delete;

    // Before init(), for an app whose player did not ask for debug: windows, stats and commands can
    // still be registered, but nothing is drawn, no command runs, no input is taken and init()
    // starts nothing. For good.
    void disable() { enabled_ = false; }
    bool enabled() const { return enabled_; }

    // The renderer must be Ready and outlive the host; window is null for an offscreen renderer,
    // which then has no input. false, having logged why, when ImGui could not start.
    bool init(SDL_Window *window, render::Renderer &renderer);
    void shutdown(); // before the renderer shuts down
    bool initialised() const;

    // Adds a window, hidden, at any time; false, having logged, when its name is taken.
    bool register_window(DebugWindow window);
    // Not from a window's own draw; false when there is none.
    bool unregister_window(std::string_view name);
    bool show_window(std::string_view name, bool visible = true); // false when there is none
    bool window_visible(std::string_view name) const;
    PanelRect window_rect(std::string_view name) const;
    std::vector<WindowInfo> windows() const; // in the order registered
    float panel_top() const; // where a window that places itself may begin, below an open console

    // The same for a stat, which starts turned off.
    bool register_stat(DebugStat stat);
    bool show_stat(std::string_view name, bool visible = true);
    bool stat_visible(std::string_view name) const;
    std::vector<std::string> stats() const; // names, in the order registered

    // Calls `listener` in every begin_frame() with its step, whatever is shown.
    void on_frame(std::function<void(const StepResult &)> listener);
    const render::Renderer *renderer() const; // null until init()

    CommandRegistry &commands() { return commands_; }
    // For App::command(): runs the line or, when disabled, logs once that debug is off; false only in
    // a build without the host.
    bool run_command(std::string_view line);
    // The console's history and key binds, kept in this folder from now on; in memory until then,
    // or for an empty name.
    void use_storage(std::string_view folder);
    ConsoleState &console();

    // What the `report` command and the error panel's Save report button call; without one there is
    // no game to report on.
    void set_reporter(Reporter reporter);
    // Saves a report and logs its name and size, on web also offering it as a download. Returns the
    // file's path, or a line that says why there is none.
    std::string save_report(std::string_view reason, const ErrorReport *error = nullptr);

    // For App::claims_input(), once per event and before process_event(): whether the event is the
    // host's, so the game must not see it. F1 and the grave key always are; a press is when it
    // begins on a window, until released, as is the wheel over one; keys are when bound, while the
    // console is open and while ImGui wants them.
    bool claims_input(const SDL_Event &event);
    // Every SDL event; true when it opened or closed the console or ran a bound key's line, and the
    // app should then ignore it.
    bool process_event(const SDL_Event &event);

    // Opens the error panel, or replaces what it shows, whatever else is shown; it
    // stays until its Resume button is pressed or hide_error().
    void show_error(ErrorReport report);
    void hide_error();
    // Its Save report button saves one about the error it shows.
    bool take_resume(); // whether Resume was pressed since the last call

    // Tells the on_frame() listeners; true when an ImGui frame is open, that is when initialised
    // with any window or stat shown.
    bool begin_frame(const StepResult &step);
    void end_frame(render::RenderPass &pass);

    PanelRect error_panel_rect() const { return window_rect(error_window); }

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    CommandRegistry commands_;
    bool enabled_ = true;
    bool refusal_logged_ = false; // while disabled
};

#else

inline constexpr bool debug_host_built = false;

// COGS_DEBUG_HOST=OFF (Release): the same calls, doing nothing, so no ImGui is built or linked.
class DebugHost {
  public:
    void disable() {}
    bool enabled() const { return false; }
    bool init(SDL_Window *, render::Renderer &) { return true; }
    void shutdown() {}
    bool initialised() const { return false; }
    bool register_window(DebugWindow) { return false; }
    bool show_window(std::string_view, bool = true) { return false; }
    bool window_visible(std::string_view) const { return false; }
    PanelRect window_rect(std::string_view) const { return {}; }
    std::vector<WindowInfo> windows() const { return {}; }
    bool run_command(std::string_view) { return false; }
    void use_storage(std::string_view) {}
    void set_reporter(const Reporter &) {}
    bool claims_input(const SDL_Event &) { return false; }
    bool process_event(const SDL_Event &) { return false; }
    void show_error(ErrorReport) {}
    void hide_error() {}
    bool take_resume() { return false; }
    bool begin_frame(const StepResult &) { return false; }
    void end_frame(render::RenderPass &) {}
    PanelRect error_panel_rect() const { return {}; }
};

#endif

} // namespace cogs::debug
