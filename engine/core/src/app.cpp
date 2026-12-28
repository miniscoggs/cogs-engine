#include "cogs/core/app_host.h"
#include "cogs/core/crash_handler.h"
#include "cogs/core/input_script.h"
#include "cogs/core/memory.h"

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace cogs {

namespace {

struct HostState {
    std::unique_ptr<App> app;
    std::uint64_t frames_run = 0;
    bool app_init_called = false;
    InputScript script; // from --simulate
    std::size_t next_script_line = 0;
    std::vector<SDL_Event> script_events; // reused each frame
};

SDL_AppResult to_sdl(AppResult result) {
    switch (result) {
    case AppResult::Continue:
        return SDL_APP_CONTINUE;
    case AppResult::Success:
        return SDL_APP_SUCCESS;
    case AppResult::Failure:
        break;
    }
    return SDL_APP_FAILURE;
}

// Reads and checks the --simulate script against the app's actions; false, having logged, if not.
bool load_input_script(HostState &state, const std::string &path) {
    std::size_t size = 0;
    void *contents = SDL_LoadFile(path.c_str(), &size);
    if (contents == nullptr) {
        SDL_Log("cogs: cannot read input script '%s': %s", path.c_str(), SDL_GetError());
        return false;
    }
    state.script = parse_input_script({static_cast<const char *>(contents), size});
    SDL_free(contents);
    std::string error = state.script.error;
    const std::vector<InputScriptLine> &lines = state.script.lines;
    for (std::size_t index = 0; error.empty() && index < lines.size(); ++index) {
        append_script_events(lines[index], state.app->action_map(), ScriptWindow{},
                             state.script_events, error);
    }
    state.script_events.clear();
    if (!error.empty()) {
        SDL_Log("cogs: input script '%s': %s", path.c_str(), error.c_str());
        return false;
    }
    SDL_Log("cogs: playing %zu scripted input steps from '%s'", state.script.lines.size(),
            path.c_str());
    return true;
}

} // namespace

AppResult App::event(const SDL_Event &event) {
    return event.type == SDL_EVENT_QUIT ? AppResult::Success : AppResult::Continue;
}

void App::command(std::string_view line) {
    SDL_Log("cogs: '%.*s': not in this build", static_cast<int>(line.size()), line.data());
}

void App::iterate() {
    frame_arena_.reset();
    update_pointer_space();
    const std::uint64_t real_ns = clock_.lap_ns();
    const std::uint64_t fixed_ns = config_.command_line.frame_ms * nanoseconds_per_millisecond;
    last_step_ = stepper_.advance(fixed_ns > 0 ? fixed_ns : real_ns);
    if (config_.input_every_frame) {
        input_.end_frame(input_frame_);
        frame(last_step_.frame_ns);
        input_frame_.clear_edges();
    } else if (last_step_.ticks > 0) { // a frame with no tick keeps collecting for the next one
        input_.end_frame(input_frame_);
    }
    for (std::uint32_t tick_index = 0; tick_index < last_step_.ticks; ++tick_index) {
        tick();
        input_frame_.clear_edges();
    }
    render(last_step_.alpha);
}

void App::set_action_map(input::ActionMap map) {
    input_.set_action_map(std::move(map));
    input_frame_ = input::InputFrame();
}

void App::update_pointer_space() {
    int width_pixels = 0;
    int height_pixels = 0;
    SDL_GetWindowSizeInPixels(window_, &width_pixels, &height_pixels);
    input_.set_pointer_space(static_cast<float>(width_pixels), static_cast<float>(height_pixels),
                             SDL_GetWindowPixelDensity(window_));
}

SDL_AppResult AppHost::init(void **appstate, AppFactory make_app, int argc, char **argv) {
    if (!memory::install_sdl_allocator()) { // before any SDL call can allocate, eg Clock's
        SDL_Log("cogs: SDL_SetMemoryFunctions failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    crash::install(); // in the builds that have it
    auto *state = new HostState;
    state->app = make_app();
    *appstate = state; // SDL calls quit() even when init fails, which frees it

    CommandLine command_line = parse_command_line(argc, argv);
    if (!command_line.error.empty()) {
        SDL_Log("cogs: %s", command_line.error.c_str());
        return SDL_APP_FAILURE;
    }
    for (const std::string &argument : command_line.ignored) {
        SDL_Log("cogs: ignoring unknown argument '%s'", argument.c_str());
    }
    App &hosted_app = *state->app;
    if (command_line.width > 0) {
        hosted_app.config_.width = command_line.width;
        hosted_app.config_.height = command_line.height;
    }
    hosted_app.config_.command_line = std::move(command_line);
    if (hosted_app.config_.tick_rate == 0 || hosted_app.config_.max_ticks_per_frame == 0) {
        SDL_Log("cogs: tick_rate and max_ticks_per_frame must be at least 1");
        return SDL_APP_FAILURE;
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("cogs: SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) { // playable without
        SDL_Log("cogs: no controller support: %s", SDL_GetError());
    }
    const AppConfig &config = hosted_app.config_;
    hosted_app.window_ =
        SDL_CreateWindow(config.title.c_str(), config.width, config.height, SDL_WINDOW_RESIZABLE);
    if (hosted_app.window_ == nullptr) {
        SDL_Log("cogs: SDL_CreateWindow failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    hosted_app.update_pointer_space(); // for events that arrive before the first frame
    state->app_init_called = true;
    AppResult result = hosted_app.init();
    // checked against the actions init() left, as a scripted game binds its own there
    if (result == AppResult::Continue && !config.command_line.simulate_path.empty() &&
        !load_input_script(*state, config.command_line.simulate_path)) {
        return SDL_APP_FAILURE;
    }
    hosted_app.clock_.reset(); // so the first frame's delta does not include start-up
    return to_sdl(result);
}

SDL_AppResult AppHost::event(void *appstate, SDL_Event *event) {
    App &app = *static_cast<HostState *>(appstate)->app;
    if (!app.claims_input(*event)) {
        app.input_.handle_event(*event);
    }
    const AppResult result = app.event(*event);
    return to_sdl(result == AppResult::Success ? app.quit_result_ : result);
}

SDL_AppResult AppHost::play_script(void *appstate) {
    HostState &state = *static_cast<HostState *>(appstate);
    App &app = *state.app;
    const std::vector<InputScriptLine> &lines = state.script.lines;
    int width_pixels = 0;
    int height_pixels = 0;
    SDL_GetWindowSizeInPixels(app.window_, &width_pixels, &height_pixels);
    const float density = SDL_GetWindowPixelDensity(app.window_); // 0 on failure
    const ScriptWindow window = {
        SDL_GetWindowID(app.window_), static_cast<float>(std::max(width_pixels, 1)),
        static_cast<float>(std::max(height_pixels, 1)), density > 0.0f ? density : 1.0f};
    for (; state.next_script_line < lines.size() &&
           lines[state.next_script_line].frame <= state.frames_run;
         ++state.next_script_line) {
        if (lines[state.next_script_line].kind == InputScriptLine::Kind::Command) {
            app.command(lines[state.next_script_line].command);
            continue;
        }
        state.script_events.clear();
        std::string error; // the lines were checked when the script was loaded
        append_script_events(lines[state.next_script_line], app.action_map(), window,
                             state.script_events, error);
        for (SDL_Event &event : state.script_events) {
            SDL_AppResult result = AppHost::event(appstate, &event);
            if (result != SDL_APP_CONTINUE) {
                return result;
            }
        }
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult AppHost::iterate(void *appstate) {
    HostState &state = *static_cast<HostState *>(appstate);
    if (state.frames_run == 0) { // after init(), so commands it added exist
        for (const std::string &line : state.app->config_.command_line.startup_commands) {
            state.app->command(line);
        }
    }
    // scripted input arrives as if SDL had delivered it before this frame
    SDL_AppResult scripted = play_script(appstate);
    if (scripted != SDL_APP_CONTINUE) {
        return scripted;
    }
    state.app->iterate();
    ++state.frames_run;
    if (state.app->quit_failed_) {
        return SDL_APP_FAILURE;
    }
    std::uint64_t exit_after = state.app->config_.command_line.exit_after_frames();
    bool frames_done = exit_after > 0 && state.frames_run >= exit_after;
    return state.app->quit_requested_ || frames_done ? to_sdl(state.app->quit_result_)
                                                     : SDL_APP_CONTINUE;
}

void AppHost::quit(void *appstate, SDL_AppResult /*result*/) {
    auto *state = static_cast<HostState *>(appstate);
    if (state == nullptr) {
        return;
    }
    if (state->app_init_called) {
        state->app->quit();
    }
    if (state->app->window_ != nullptr) {
        SDL_DestroyWindow(state->app->window_);
    }
    delete state; // SDL_Quit runs after this returns
}

} // namespace cogs
