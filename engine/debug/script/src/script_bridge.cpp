#include "cogs/debug/script_bridge.h"

#include "cogs/debug/debug_host.h"
#include "cogs/debug/script_commands.h"
#include "cogs/debug/script_displays.h"

#include <SDL3/SDL_log.h>

#include <memory>

namespace cogs::debug {

void register_script_bridge(const game::DebugTarget &target) {
    SDL_Log("cogs-debug: script");
    const auto commands =
        std::make_shared<ScriptCommands>(target.host.commands(), target.runtime);
    const auto displays = std::make_shared<ScriptDisplays>(target.host, target.runtime);
    target.modules.push_back(commands->module_factory());
    target.modules.push_back(displays->module_factory());
    target.after_load.push_back([commands, displays] {
        commands->adopt();
        displays->adopt();
    });
}

} // namespace cogs::debug
