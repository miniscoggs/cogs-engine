#pragma once

// Include in exactly one source file of a game's executable, then write
// COGS_SCRIPTED_APP_MAIN("path/to/game.lua", "path/to/assets") there, as the file that
// cogs_add_scripted_app (in cmake/cogs_scripts.cmake) generates for an app with no SOURCES does. It
// defines COGS_APP_BUNDLE and COGS_APP_ASSETS_DIR for the file, COGS_APP_ENGINE_ASSETS_DIR, the
// engine's own assets, which the macro adds after the game's, COGS_APP_MODULE_<NAME> for each of its
// MODULES, COGS_APP_DEBUG_<NAME> for each debug library and, with DEBUG_FLAG,
// COGS_APP_NEEDS_DEBUG_FLAG.

#include "cogs/core/app_main.h"
#include "cogs/game/scripted_app.h"

#ifdef COGS_APP_MODULE_UI
#include "cogs/ui/ui_module.h"
#endif
#ifdef COGS_APP_DEBUG_PERF
#include "cogs/debug/perf.h"
#endif
#ifdef COGS_APP_DEBUG_VIEW
#include "cogs/debug/view.h"
#endif
#ifdef COGS_APP_DEBUG_ASSETS
#include "cogs/debug/assets.h"
#endif
#ifdef COGS_APP_DEBUG_SCRIPT
#include "cogs/debug/script_bridge.h"
#endif
#ifdef COGS_APP_DEBUG_TOOLS
#include "cogs/debug/tools.h"
#endif
#ifdef COGS_APP_DEBUG_DEV
#include "cogs/dev/dev_tools.h"
#endif

#include <optional>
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

#ifdef COGS_APP_DEBUG_PERF
// The display knows clocks and counts, not runtimes, so that an app without a script can have it.
inline void register_perf(const DebugTarget &target) {
    debug::register_perf(target.host, [target]() -> std::optional<debug::GameFigures> {
        if (target.runtime == nullptr) {
            return std::nullopt;
        }
        GameRuntime &runtime = *target.runtime;
        return debug::GameFigures{runtime.clock(), runtime.setup().tick_rate > 0,
                                  runtime.script().memory_bytes(), runtime.native_calls(),
                                  runtime.held_by_error(), runtime.held_by_tools()};
    });
}
#endif

#ifdef COGS_APP_DEBUG_VIEW
inline void register_view(const DebugTarget &target) {
    debug::register_view(
        target.host,
        [target] { return target.runtime != nullptr ? &target.runtime->tree() : nullptr; },
        target.assets);
}
#endif

#ifdef COGS_APP_DEBUG_ASSETS
inline void register_assets(const DebugTarget &target) {
    debug::register_assets(target.host, target.assets);
}
#endif

// The debug libraries the executable was linked with.
inline std::vector<DebugRegistration> linked_debug_libraries() {
    std::vector<DebugRegistration> libraries;
#ifdef COGS_APP_DEBUG_PERF
    libraries.push_back(&register_perf);
#endif
#ifdef COGS_APP_DEBUG_VIEW
    libraries.push_back(&register_view);
#endif
#ifdef COGS_APP_DEBUG_ASSETS
    libraries.push_back(&register_assets);
#endif
#ifdef COGS_APP_DEBUG_SCRIPT
    libraries.push_back(&debug::register_script_bridge);
#endif
#ifdef COGS_APP_DEBUG_TOOLS
    libraries.push_back(&debug::register_tools);
#endif
#ifdef COGS_APP_DEBUG_DEV
    libraries.push_back(&dev::register_dev_tools);
#endif
    return libraries;
}

#ifdef COGS_APP_NEEDS_DEBUG_FLAG
inline constexpr bool needs_debug_flag = true;
#else
inline constexpr bool needs_debug_flag = false;
#endif

} // namespace cogs::game

#define COGS_SCRIPTED_APP_MAIN(bundle_path, assets_dir)                                            \
    namespace {                                                                                    \
    class CogsScriptedMain final : public cogs::game::ScriptedApp {                                \
      public:                                                                                      \
        CogsScriptedMain()                                                                         \
            : ScriptedApp({bundle_path,                                                            \
                           {assets_dir, COGS_APP_ENGINE_ASSETS_DIR},                               \
                           cogs::game::linked_modules(),                                           \
                           cogs::game::linked_debug_libraries(),                                   \
                           cogs::game::needs_debug_flag}) {}                                       \
    };                                                                                             \
    }                                                                                              \
    COGS_APP_MAIN(CogsScriptedMain)
