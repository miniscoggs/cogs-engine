// Cog Catcher's debug actions. The headless debug entry imports this too, so it needs no debug library.

import { defineDebugAction } from "@cogs/engine/debug/actions";

import { LANES } from "../rules/cog_catcher";
import type { CogCatcherEvent, CogCatcherState } from "../rules/cog_catcher";

/** Adds a cog at the top of a lane; throws off the grid or once the game is over. */
const spawnCog = defineDebugAction("spawn", (state: CogCatcherState, { lane }: { lane: number }): CogCatcherEvent[] => {
    if (state.phase !== "playing") {
        throw new Error("the game is over");
    }
    if (!Number.isInteger(lane) || lane < 0 || lane >= LANES) {
        throw new Error(`there is no lane ${tostring(lane)}`);
    }
    const id = state.nextId++;
    state.cogs.push({ id, lane, y: 0 });
    return [{ type: "cogSpawned", id, lane }];
});

/** Takes a cog out of play, neither caught nor missed; throws when there is none of that id. */
const removeCog = defineDebugAction("remove", (state: CogCatcherState, { id }: { id: number }): never[] => {
    const remaining = state.cogs.filter((cog) => cog.id !== id);
    if (remaining.length === state.cogs.length) {
        throw new Error(`there is no cog ${tostring(id)}`);
    }
    state.cogs = remaining;
    return [];
});

export { removeCog, spawnCog };
