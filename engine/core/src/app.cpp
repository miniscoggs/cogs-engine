#include "cogs/core/app_host.h"
#include "cogs/core/memory.h"

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_video.h>

namespace cogs {

namespace {

struct HostState {
    std::unique_ptr<App> app;
    std::uint64_t frames_run = 0;
    bool app_init_called = false;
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

} // namespace

AppResult App::event(const SDL_Event &event) {
    return event.type == SDL_EVENT_QUIT ? AppResult::Success : AppResult::Continue;
}

void App::iterate() {
    frame_arena_.reset();
    update_pointer_space();
    last_step_ = stepper_.advance(clock_.lap_ns());
    if (last_step_.ticks > 0) { // a frame with no tick keeps collecting for the next one
        input_.end_frame(input_frame_);
    }
    for (std::uint32_t tick_index = 0; tick_index < last_step_.ticks; ++tick_index) {
        tick();
        input_frame_.clear_edges();
    }
    render(last_step_.alpha);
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
    auto *state = new HostState{make_app()};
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
    hosted_app.config_.command_line = std::move(command_line);
    if (hosted_app.config_.tick_rate == 0 || hosted_app.config_.max_ticks_per_frame == 0) {
        SDL_Log("cogs: tick_rate and max_ticks_per_frame must be at least 1");
        return SDL_APP_FAILURE;
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("cogs: SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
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
    hosted_app.clock_.reset(); // so the first frame's delta does not include start-up
    return to_sdl(result);
}

SDL_AppResult AppHost::event(void *appstate, SDL_Event *event) {
    App &app = *static_cast<HostState *>(appstate)->app;
    app.input_.handle_event(*event);
    return to_sdl(app.event(*event));
}

SDL_AppResult AppHost::iterate(void *appstate) {
    HostState &state = *static_cast<HostState *>(appstate);
    state.app->iterate();
    ++state.frames_run;
    std::uint64_t exit_after = state.app->config_.command_line.exit_after_frames();
    bool frames_done = exit_after > 0 && state.frames_run >= exit_after;
    return state.app->quit_requested_ || frames_done ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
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
