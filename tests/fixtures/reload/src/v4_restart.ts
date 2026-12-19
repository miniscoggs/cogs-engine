// A version whose state changed and which starts again.

import { makeReloadGame } from "./game";
import { startReloadApp } from "./app";

const { add, count, scenes, ticks, version, visits } = startReloadApp({
    version: 4,
    game: makeReloadGame({ stateVersion: 2, onStateVersionChange: "restart" }),
    sprites: 4,
});

export { add, count, scenes, ticks, version, visits };
