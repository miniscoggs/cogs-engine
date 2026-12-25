#include "cogs/debug/tools.h"

#include <SDL3/SDL_log.h>

namespace cogs::debug {

void register_tools(const game::DebugTarget & /*target*/) { SDL_Log("cogs-debug: tools"); }

} // namespace cogs::debug
