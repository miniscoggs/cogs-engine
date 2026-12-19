// A version whose state changed, replaying into rules that reject amounts from 3 up.

import { makeReloadGame } from "./game";
import { startReloadApp } from "./app";

const { add, count, scenes, ticks, version, visits } = startReloadApp({
    version: 5,
    game: makeReloadGame({ stateVersion: 2, onStateVersionChange: "replay", rejectFrom: 3 }),
    sprites: 4,
});

export { add, count, scenes, ticks, version, visits };
