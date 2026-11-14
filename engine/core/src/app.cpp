#include "cogs/core/app_host.h"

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

SDL_AppResult AppHost::init(void **appstate, std::unique_ptr<App> app, int argc, char **argv) {
    auto *state = new HostState{std::move(app)};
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

    state->app_init_called = true;
    return to_sdl(hosted_app.init());
}

SDL_AppResult AppHost::event(void *appstate, SDL_Event *event) {
    return to_sdl(static_cast<HostState *>(appstate)->app->event(*event));
}

SDL_AppResult AppHost::iterate(void *appstate) {
    HostState &state = *static_cast<HostState *>(appstate);
    AppResult result = state.app->iterate();
    ++state.frames_run;
    std::uint64_t exit_after = state.app->config_.command_line.exit_after_frames();
    if (result == AppResult::Continue && exit_after > 0 && state.frames_run >= exit_after) {
        return SDL_APP_SUCCESS;
    }
    return to_sdl(result);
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
