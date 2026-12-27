import { beforeEach, describe, expect, fakeDev, installFakeNatives, it } from "../../testing";
import type { FakeNatives } from "../../testing";

import { appHooks } from "../../app/hooks";
import { parseReport } from "../../app/report";
import { startGame } from "../../app/start";
import { defineApp } from "../../app/store";
import { serialisePlain } from "../../game";
import { defineGame } from "../../rules";
import { definePersisted } from "../../storage/persisted";
import { playReport } from "./replay_player";

interface WalkState {
    position: number;
    ticks: number;
}
type WalkAction = { type: "walk"; steps: number };

const walkGame = defineGame({
    stateVersion: 1,
    tickRate: 10,
    initial: (seed: number): WalkState => ({ position: seed, ticks: 0 }),
    apply: (state: WalkState, action: WalkAction | { type: "tick" }): never[] => {
        if (action.type === "tick") {
            state.ticks++;
        } else {
            state.position = state.position * 2 + action.steps + state.ticks;
        }
        return [];
    },
    observe: (state: WalkState) => state,
    legalActions: () => [],
    terminal: () => false,
});
const turnGame = { ...walkGame };
delete (turnGame as { tickRate?: number }).tickRate; // an undefined in the spread would leave it

describe("the replay player", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        fakeDev.replayMatched = undefined;
        appHooks.seed = undefined;
        appHooks.appState = undefined;
        appHooks.drive = undefined;
        appHooks.inputOpen = undefined;
        appHooks.started.length = 0;
    });

    const inputs: string[] = [];
    /**
     * Starts a game.
     *
     * @param game - The game.
     * @param screen - The app's first screen.
     * @param seed - The seed it is given.
     */
    const launch = (game: typeof walkGame, screen = "title", seed = 3) => {
        const store = defineApp({ initial: () => ({ screen }), apply: () => undefined });
        const app = startGame({
            id: "walk",
            title: "Walk",
            designSize: { width: 100, height: 100 },
            game,
            app: store,
            seed,
            input: (_app, event) => inputs.push(event.type),
        });
        // asked once, as the game starts; left set, they would reach other files' tests
        appHooks.seed = undefined;
        appHooks.appState = undefined;
        appHooks.started.length = 0;
        return { app, store };
    };

    /**
     * Plays a game and returns its report's text.
     *
     * @param game - The game.
     */
    const record = (game: typeof walkGame): string => {
        const { app } = launch(game, "path", 7);
        app.dispatch({ type: "walk", steps: 1 });
        fake.runFrame({ ticks: 2 });
        app.dispatch({ type: "walk", steps: 2 });
        app.dispatch({ type: "walk", steps: 3 });
        fake.runFrame({ ticks: 3 });
        return fake.files.get(fake.report("command") ?? "") ?? "";
    };

    it("starts from the report's seed and app state and applies each action on its tick", () => {
        playReport(record(walkGame));
        const { app, store } = launch(walkGame);
        expect(app.host.seed).toBe(7);
        expect(store.state).toEqual({ screen: "path" });
        inputs.length = 0;
        fake.runFrame({ ticks: 1, events: [{ type: "pointerDown" }] });
        expect(app.host.log).toHaveLength(1);
        fake.runFrame({ ticks: 0 });
        fake.runFrame({ ticks: 8 }); // more than are left, which must not run
        expect(app.host.ticks).toBe(5);
        expect(app.host.log.map((entry) => entry.tick)).toEqual([0, 2, 2]);
        expect(inputs).toEqual([]);
        expect(fakeDev.replayMatched).toBe(true);
        expect(fake.paused.has("debug")).toBe(true);
        // from here on it is an ordinary game
        fake.runFrame({ ticks: 1, events: [{ type: "pointerDown" }] });
        expect(app.host.ticks).toBe(6);
        expect(inputs).toEqual(["pointerDown"]);
    });

    it("plays a report the engine wrote itself to its end, checking it at its snapshot", () => {
        const report = parseReport(record(walkGame));
        const state: WalkState = { position: 15, ticks: 2 };
        report.snapshot = { state, tick: 2, logLength: 1 };
        report.stateHash = cogs_native.storage_checksum(serialisePlain(state));
        definePersisted({ kind: "report", name: "engine", schema: 1, defaults: report }).save(report);
        playReport(fake.files.get("engine.json") ?? "");
        const { app } = launch(walkGame);
        fake.runFrame({ ticks: 8 });
        expect(app.host.ticks).toBe(5);
        expect(fakeDev.replayMatched).toBe(true);
    });

    it("says when the state differs", () => {
        const text = record(walkGame);
        playReport(text);
        const changed: typeof walkGame = {
            ...walkGame,
            apply: (state, action) => {
                state.position++;
                return walkGame.apply(state, action);
            },
        };
        launch(changed);
        fake.runFrame({ ticks: 5 });
        expect(fakeDev.replayMatched).toBe(false);
    });

    it("spaces out a turn-based game's actions, and waits while the tools hold the game", () => {
        playReport(record(turnGame));
        const { app } = launch(turnGame);
        fake.runFrame({ delta: 0.2 });
        expect(app.host.log).toHaveLength(0);
        fake.runFrame({ delta: 0.2 });
        fake.runFrame({ delta: 0.2 });
        expect(app.host.log).toHaveLength(1);
        fake.paused.add("debug");
        fake.runFrame({ delta: 5 });
        expect(app.host.log).toHaveLength(1);
        fake.paused.delete("debug");
        fake.runFrame({ delta: 0.3 });
        fake.runFrame({ delta: 0.3 });
        expect(app.host.log).toHaveLength(3);
        expect(fakeDev.replayMatched).toBe(true);
    });

    it("asks for the ticks a menu left open would hold back", () => {
        playReport(record(walkGame));
        launch(walkGame);
        fake.paused.add("menu");
        fake.runFrame({ delta: 0.06 });
        expect(fake.clockSteps).toBe(0);
        fake.runFrame({ delta: 0.06 });
        expect(fake.clockSteps).toBe(1);
        fake.runFrame({ ticks: 1 });
        fake.paused.add("debug");
        fake.runFrame({ delta: 1 });
        expect(fake.clockSteps).toBe(1);
    });

    it("carries on after a hot reload, and leaves a game that was played on alone", () => {
        const text = record(walkGame);
        playReport(text);
        launch(walkGame);
        fake.runFrame({ ticks: 3 });
        fake.carried = fake.save();
        playReport(text);
        const middle = launch(walkGame).app;
        expect(middle.host.ticks).toBe(3);
        fake.runFrame({ ticks: 2 });
        expect(fakeDev.replayMatched).toBe(true);
        fake.runFrame({ ticks: 1 });
        fakeDev.replayMatched = undefined;
        fake.carried = fake.save();
        playReport(text);
        launch(walkGame);
        fake.runFrame({ ticks: 1 });
        expect(fakeDev.replayMatched).toBe(undefined);
    });

    it("starts the game as ever when the report cannot be used", () => {
        const [damaged] = string.gsub(record(walkGame), '"seed":7', '"seed":8');
        playReport(damaged);
        expect(launch(walkGame).app.host.seed).toBe(3);
        fake.runFrame({ ticks: 1 });
        expect(fakeDev.replayMatched).toBe(undefined);

        playReport(record(walkGame));
        launch({ ...walkGame, stateVersion: 2 });
        fake.runFrame({ ticks: 9 });
        expect(fakeDev.replayMatched).toBe(undefined);
    });
});
