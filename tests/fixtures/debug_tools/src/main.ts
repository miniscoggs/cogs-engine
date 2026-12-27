// The debug tools fixture's game: one box on the screen and the rules' ticks.

import { createSprite, defineControls, defineScene, log, startGame } from "@cogs/engine";

import { partsGame } from "./rules/parts";
import { session } from "./session";

const controls = defineControls({
    contexts: { play: ["probe"] },
    presets: { keyboard: [{ id: "standard", bindings: { probe: ["F1", "`"] } }] },
});

const box = defineScene(partsGame, {
    id: "box",
    contexts: ["play"],
    enter: (ctx) => {
        createSprite(ctx.screen, { size: { x: 16, y: 16 }, position: { x: 32, y: 32 }, tint: { r: 0, g: 1, b: 1, a: 1 } });
    },
    update: () => session.inUpdate?.(),
    input: (_ctx, event) => {
        // tools/verify.py checks that the debug host's keys reach a game whose debug is off
        if (event.type === "actionPressed") {
            log(`fixture: ${event.type} ${event.action}`);
        }
    },
});

session.app = startGame({
    id: "debug-tools-fixture",
    title: "Debug tools fixture",
    designSize: { width: 64, height: 64 },
    controls,
    game: partsGame,
    seed: 7,
    scenes: [box],
    controller: () => ["box"],
});
