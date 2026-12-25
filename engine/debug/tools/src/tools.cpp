#include "cogs/debug/tools.h"

#include "cogs/debug/debug_host.h"

#include <SDL3/SDL_log.h>

namespace cogs::debug {

void register_tools(const game::DebugTarget &target) {
    SDL_Log("cogs-debug: tools");
    target.host.commands().allow_dev_tier();
}

} // namespace cogs::debug
