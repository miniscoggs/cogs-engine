// Cog Catcher's entry in a build with the debug host: its debug code, then the game, which must come
// last so that what the debug code registers is there before the game starts.

import "@cogs/engine/debug/displays/state";
import "@cogs/engine/debug/displays/log";
import "@cogs/engine/debug/tools/edit";
import "@cogs/engine/debug/tools/timeline";
import "@cogs/engine/debug/dev/auto_report";
import "@cogs/engine/debug/dev/replay_player";

import "./actions";
import "./commands";
import "./cogs_display";

import "../main";
