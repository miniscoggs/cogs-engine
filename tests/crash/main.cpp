// The crashing game as a game executable, with the module it crashes by.

#include "crash_module.h"

#include "cogs/game/scripted_app_main.h"

namespace {

class CrashApp final : public cogs::game::ScriptedApp {
  public:
    CrashApp()
        : ScriptedApp({COGS_APP_BUNDLE,
                       {COGS_APP_ASSETS_DIR, COGS_APP_ENGINE_ASSETS_DIR},
                       {&crash_app::make_crash_module},
                       cogs::game::linked_debug_libraries(),
                       cogs::game::needs_debug_flag}) {}
};

} // namespace

COGS_APP_MAIN(CrashApp)
