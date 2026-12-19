// Version 2 of the hot reload fixture: new view code, the same state.

import { makeReloadGame } from "./game";
import { startReloadApp } from "./app";

const { add, count, scenes, ticks, version, visits } = startReloadApp({
    version: 2,
    game: makeReloadGame({ stateVersion: 1 }),
    sprites: 4,
});

export { add, count, scenes, ticks, version, visits };
