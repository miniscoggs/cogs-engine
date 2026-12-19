// A version whose state changed and which replays the action log into its rules.

import { makeReloadGame } from "./game";
import { startReloadApp } from "./app";

const { add, count, scenes, ticks, version, visits } = startReloadApp({
    version: 3,
    game: makeReloadGame({ stateVersion: 2, onStateVersionChange: "replay" }),
    sprites: 4,
});

export { add, count, scenes, ticks, version, visits };
