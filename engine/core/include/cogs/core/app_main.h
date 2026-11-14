#pragma once

// Include in exactly one source file of an executable, then write COGS_APP_MAIN(MyApp) there.
// SDL then owns the entry point: main() on desktop, the browser's frame callback on web.

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>

#include "cogs/core/app_host.h"

#include <memory>

#define COGS_APP_MAIN(AppType)                                                                     \
    SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {                           \
        return cogs::AppHost::init(                                                                \
            appstate, []() -> std::unique_ptr<cogs::App> { return std::make_unique<AppType>(); },  \
            argc, argv);                                                                           \
    }                                                                                              \
    SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {                                 \
        return cogs::AppHost::event(appstate, event);                                              \
    }                                                                                              \
    SDL_AppResult SDL_AppIterate(void *appstate) { return cogs::AppHost::iterate(appstate); }      \
    void SDL_AppQuit(void *appstate, SDL_AppResult result) {                                       \
        cogs::AppHost::quit(appstate, result);                                                     \
    }
