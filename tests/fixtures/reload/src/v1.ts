// Version 1 of the hot reload fixture.

import { makeReloadGame } from "./game";
import { startReloadApp } from "./app";

const { add, count, scenes, ticks, version, visits } = startReloadApp({
    version: 1,
    game: makeReloadGame({ stateVersion: 1 }),
    sprites: 3,
});

export { add, count, scenes, ticks, version, visits };
