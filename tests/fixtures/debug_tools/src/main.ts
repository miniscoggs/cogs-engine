// The debug tools fixture's game: one box on the screen and the rules' ticks.

import { createSprite, defineScene, startGame } from "@cogs/engine";

import { partsGame } from "./rules/parts";
import { session } from "./session";

const box = defineScene(partsGame, {
    id: "box",
    enter: (ctx) => {
        createSprite(ctx.screen, { size: { x: 16, y: 16 }, position: { x: 32, y: 32 }, tint: { r: 0, g: 1, b: 1, a: 1 } });
    },
    update: () => session.inUpdate?.(),
});

session.app = startGame({
    id: "debug-tools-fixture",
    title: "Debug tools fixture",
    designSize: { width: 64, height: 64 },
    game: partsGame,
    seed: 7,
    scenes: [box],
    controller: () => ["box"],
});
