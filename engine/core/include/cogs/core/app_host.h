#pragma once

#include "cogs/core/app.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>

#include <memory>

namespace cogs {

// The bridge from SDL's four main callbacks to an App. Used only by COGS_APP_MAIN.
struct AppHost {
    static SDL_AppResult init(void **appstate, std::unique_ptr<App> app, int argc, char **argv);
    static SDL_AppResult event(void *appstate, SDL_Event *event);
    static SDL_AppResult iterate(void *appstate);
    static void quit(void *appstate, SDL_AppResult result);
};

} // namespace cogs
