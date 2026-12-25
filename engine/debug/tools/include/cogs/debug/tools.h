#pragma once

#include "cogs/game/debug_library.h"

namespace cogs::debug {

// Adds the commands pause, resume, step and timescale, and lets scripts add dev commands.
void register_tools(const game::DebugTarget &target);

} // namespace cogs::debug
