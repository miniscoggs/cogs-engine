#pragma once

// Include in exactly one source file of a game's executable, then write
// COGS_SCRIPTED_APP_MAIN("path/to/game.lua", "path/to/assets") there. cogs_add_scripted_app (in
// cmake/cogs_scripts.cmake) defines COGS_APP_BUNDLE and COGS_APP_ASSETS_DIR for it.

#include "cogs/core/app_main.h"
#include "cogs/game/scripted_app.h"

#define COGS_SCRIPTED_APP_MAIN(bundle_path, assets_dir)                                            \
    namespace {                                                                                    \
    class CogsScriptedMain final : public cogs::game::ScriptedApp {                                \
      public:                                                                                      \
        CogsScriptedMain() : ScriptedApp({bundle_path, assets_dir}) {}                             \
    };                                                                                             \
    }                                                                                              \
    COGS_APP_MAIN(CogsScriptedMain)
