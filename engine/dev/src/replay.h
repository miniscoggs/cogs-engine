#pragma once

#include "cogs/game/debug_library.h"

namespace cogs::dev {

// Hands the text of --replay's file to every script the app loads, which plays it
// (packages/engine/src/debug/dev/replay_player.ts), and adds how it ended to the exit report as
// `replay`: match or differ.
void add_replay(const game::DebugTarget &target);

} // namespace cogs::dev
