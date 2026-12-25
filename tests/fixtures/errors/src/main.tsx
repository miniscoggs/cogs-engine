// A game that goes wrong on request: each action throws from one place, for tools/verify.py to
// check how far the engine goes to recover. It logs its state's hash when asked, to show whether an
// error changed it.

import { defineControls, defineScene, log, serialisePlain, startGame } from "@cogs/engine";
import { defineGame } from "@cogs/engine/rules";
import { h, useGameState } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";

interface FaultyState {
    count: number;
    /** Makes every render of the view throw. */
    poisoned: boolean;
}
type FaultyAction = { type: "add" | "poison" } | { type: "refuse"; parts: string[] };

const faultyGame = defineGame({
    stateVersion: 1,
    initial: (): FaultyState => ({ count: 0, poisoned: false }),
    apply: (state: FaultyState, action: FaultyAction): never[] => {
        state.count++;
        if (action.type === "refuse") {
            throw new Error("the rules failed on purpose");
        }
        state.poisoned ||= action.type === "poison";
        return [];
    },
    observe: (state: FaultyState) => state,
    legalActions: (): FaultyAction[] => [{ type: "add" }],
    terminal: () => false,
});

let everyFrame = false;

/** A box that throws while the state is poisoned, and whenever a direction is pressed. */
function Faulty(): UiNode {
    const poisoned = useGameState((state: FaultyState) => state.poisoned);
    if (poisoned) {
        throw new Error("the render failed on purpose");
    }
    return (
        <box
            anchor="centre"
            width={200}
            height={100}
            fill={{ r: 0.2, g: 0.6, b: 0.4, a: 1 }}
            onNav={() => {
                throw new Error("the handler failed on purpose");
            }}
        />
    );
}

const main = defineScene(faultyGame, {
    id: "main",
    contexts: ["ui", "play"],
    enter: (ctx) => {
        ctx.mount(<Faulty />);
    },
});

startGame({
    id: "errors",
    title: "Errors",
    designSize: { width: 1280, height: 720 },
    controls: defineControls({
        contexts: { play: ["add", "report", "poison", "refuse", "break"] },
        presets: { keyboard: [{ id: "standard", bindings: { add: ["A"], report: ["R"], poison: ["P"], refuse: ["F"], break: ["B"] } }] },
    }),
    game: faultyGame,
    seed: 1,
    scenes: [main],
    controller: () => ["main"],
    input: (app, event) => {
        if (event.type !== "actionPressed") {
            return;
        }
        if (event.action === "report") {
            log(`faulty: state ${cogs_native.storage_checksum(serialisePlain(app.state, "state"))}`);
        } else if (event.action === "break") {
            everyFrame = true;
        } else if (event.action === "refuse") {
            app.dispatch({ type: "refuse", parts: ["bolt", "nut"] });
        } else if (event.action === "add" || event.action === "poison") {
            app.dispatch({ type: event.action });
        }
    },
    frame: () => {
        if (everyFrame) {
            throw new Error("the frame failed on purpose");
        }
    },
    recover: () => {
        log("faulty: back to the menu");
    },
});
