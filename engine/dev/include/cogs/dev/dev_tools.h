#pragma once

#include "cogs/game/debug_library.h"

namespace cogs::dev {

// Development tools for a scripted app: plays the report --replay names and, on desktop, reloads the
// game when its bundle changes.
void register_dev_tools(const game::DebugTarget &target);

} // namespace cogs::dev
