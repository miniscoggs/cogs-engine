// Cog Catcher's entry in a build with the debug tools: its debug code, then the game, which must come
// last so that what the debug code registers is there before the game starts.

import "./displays";

import "@cogs/engine/debug/tools/edit";
import "@cogs/engine/debug/tools/timeline";
import "@cogs/engine/debug/dev/auto_report";
import "@cogs/engine/debug/dev/replay_player";

import "./actions";
import "./commands";
import "./cogs_tools";

import "../main";
