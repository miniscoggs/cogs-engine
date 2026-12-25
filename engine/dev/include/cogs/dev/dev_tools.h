#pragma once

#include "cogs/game/debug_library.h"

namespace cogs::dev {

// Development tools for a scripted app: plays the report --replay names, saves the game as the app
// closes for --resume to carry on with and, on desktop, reloads it when its bundle changes.
void register_dev_tools(const game::DebugTarget &target);

} // namespace cogs::dev
