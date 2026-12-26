// The consumer's game: one sprite, and rules that count taps.

import { createSprite, defineControls, startGame } from "@cogs/engine";

import { tapGame } from "./rules/taps";

startGame({
    id: "cogs-consumer",
    title: "Cogs consumer",
    designSize: { width: 64, height: 64 },
    controls: defineControls({
        contexts: { play: ["tap"] },
        presets: { keyboard: [{ id: "standard", bindings: { tap: ["Space"] } }] },
    }),
    game: tapGame,
    seed: 1,
    start: () => {
        createSprite("world", { size: { x: 16, y: 16 }, position: { x: 32, y: 32 } });
    },
    input: (running, event) => {
        if (event.type === "actionPressed") {
            running.dispatch({ type: "tap" });
        }
    },
});
