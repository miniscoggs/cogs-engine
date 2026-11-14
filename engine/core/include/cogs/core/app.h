#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct SDL_Window;
union SDL_Event;

namespace cogs {

// Launch flags shared by every Cogs app.
struct CommandLine {
    std::uint64_t frames = 0;         // --frames N; 0 when absent
    bool exit = false;                // --exit: quit with code 0 once `frames` iterations have run
    std::vector<std::string> ignored; // arguments Cogs does not know, eg a platform's own
    std::string error;                // empty when the arguments parsed

    // Iterations after which the app quits (1 for a bare --exit), or 0 to run until closed.
    std::uint64_t exit_after_frames() const;
};

// argv[0] is the program and is skipped.
CommandLine parse_command_line(int argc, const char *const *argv);

struct AppConfig {
    std::string title = "Cogs";
    int width = 1280;
    int height = 720;
    int tick_rate = 60;       // fixed simulation ticks per second
    CommandLine command_line; // filled in by the host before init()
};

enum class AppResult { Continue, Success, Failure };

// One per executable, driven by SDL's main callbacks through COGS_APP_MAIN in app_main.h.
// The host creates the window from config() before init() and destroys it after quit().
class App {
  public:
    explicit App(AppConfig config) : config_(std::move(config)) {}
    virtual ~App() = default;
    App(const App &) = delete;
    App &operator=(const App &) = delete;

    virtual AppResult init() { return AppResult::Continue; }
    // The default quits when the platform asks to, eg the last window closing.
    virtual AppResult event(const SDL_Event &event);
    virtual AppResult iterate() { return AppResult::Continue; }
    virtual void quit() {}

    const AppConfig &config() const { return config_; }
    SDL_Window *window() const { return window_; }

  private:
    friend struct AppHost;

    AppConfig config_;
    SDL_Window *window_ = nullptr;
};

} // namespace cogs
