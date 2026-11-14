#pragma once

#include "cogs/core/app.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>

#include <memory>

namespace cogs {

// The bridge from SDL's four main callbacks to an App. Used only by COGS_APP_MAIN.
struct AppHost {
    using AppFactory = std::unique_ptr<App> (*)();

    // Calls make_app only once SDL's allocator is hooked, since an App's members may call SDL.
    static SDL_AppResult init(void **appstate, AppFactory make_app, int argc, char **argv);
    static SDL_AppResult event(void *appstate, SDL_Event *event);
    static SDL_AppResult iterate(void *appstate);
    static void quit(void *appstate, SDL_AppResult result);

  private:
    // Feeds the --simulate script's events for this frame through event(), as real input.
    static SDL_AppResult play_script(void *appstate);
};

} // namespace cogs
