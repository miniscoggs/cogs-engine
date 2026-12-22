#pragma once

// Include in exactly one source file of a game's executable, then write
// COGS_SCRIPTED_APP_MAIN("path/to/game.lua", "path/to/assets") there. cogs_add_scripted_app (in
// cmake/cogs_scripts.cmake) defines COGS_APP_BUNDLE and COGS_APP_ASSETS_DIR for it, and
// COGS_APP_MODULE_<NAME> for each of its MODULES.

#include "cogs/core/app_main.h"
#include "cogs/game/scripted_app.h"

#ifdef COGS_APP_MODULE_UI
#include "cogs/ui/ui_module.h"
#endif

#include <vector>

namespace cogs::game {

// The modules the executable was linked with.
inline std::vector<RuntimeModuleFactory> linked_modules() {
    std::vector<RuntimeModuleFactory> modules;
#ifdef COGS_APP_MODULE_UI
    modules.push_back(&ui::make_ui_module);
#endif
    return modules;
}

} // namespace cogs::game

#define COGS_SCRIPTED_APP_MAIN(bundle_path, assets_dir)                                            \
    namespace {                                                                                    \
    class CogsScriptedMain final : public cogs::game::ScriptedApp {                                \
      public:                                                                                      \
        CogsScriptedMain()                                                                         \
            : ScriptedApp({bundle_path, assets_dir, cogs::game::linked_modules()}) {}              \
    };                                                                                             \
    }                                                                                              \
    COGS_APP_MAIN(CogsScriptedMain)
