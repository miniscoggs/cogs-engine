#include "cogs/debug/script_bridge.h"

#include <SDL3/SDL_log.h>

namespace cogs::debug {

void register_script_bridge(const game::DebugTarget & /*target*/) { SDL_Log("cogs-debug: script"); }

} // namespace cogs::debug
