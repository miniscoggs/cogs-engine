// The running game, for Cog Catcher's display and debug tools.

import { appHooks } from "@cogs/engine/app/hooks";
import type { AppHooksGame } from "@cogs/engine/app/hooks";

import type { CogCatcherState } from "../../rules/cog_catcher";

let running: AppHooksGame | undefined;

appHooks.started.push((app) => {
    running = app;
});

/** Returns the game's state, to be read only; undefined before it has started. */
function gameState(): CogCatcherState | undefined {
    return running?.state as CogCatcherState | undefined;
}

export { gameState };
