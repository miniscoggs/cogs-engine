// A game that crashes on request, for tools/verify.py to check what a crash leaves behind. It logs the
// report of the last run's crash.

// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- the bundle lists only this file
/// <reference path="./native.d.ts" />

import { createSprite, defineControls, log, startGame } from "@cogs/engine";

import { counterGame } from "./rules/counter";

/** Past the snapshot the host takes at tick 60, so that the last action is after it. */
const LAST_ADD_TICK = 65;
const CRASH_TICK = 75;
const LAST_COUNT = 3;

let crash: cogs_native.CrashKind | undefined;

const app = startGame({
    id: "crash",
    version: "1.2.0",
    title: "Crash",
    designSize: { width: 1280, height: 720 },
    controls: defineControls({
        contexts: { play: ["add", "memory", "abort", "exception"] },
        presets: { keyboard: [{ id: "standard", bindings: { add: ["A"], memory: ["M"], abort: ["B"], exception: ["E"] } }] },
    }),
    game: counterGame,
    seed: 1,
    start: () => {
        createSprite("screen", { size: { x: 64, y: 64 } });
    },
    input: (game, event) => {
        if (event.type !== "actionPressed") {
            return;
        }
        if (event.action === "add") {
            game.dispatch({ type: "add" });
        } else if (event.action === "memory" || event.action === "abort" || event.action === "exception") {
            crash = event.action;
        }
    },
    frame: (game) => {
        if (crash === undefined) {
            return;
        }
        if (game.state.ticks >= LAST_ADD_TICK && game.state.count < LAST_COUNT) {
            game.dispatch({ type: "add" });
        }
        if (game.state.ticks >= CRASH_TICK) {
            cogs_native.crash_on_purpose(crash);
        }
    },
});

if (app.crashReport !== undefined) {
    log(`crash: the last run left ${app.crashReport}`);
}
