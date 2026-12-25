import { defineGame } from "../rules";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { appHooks } from "./hooks";
import { input } from "./input";
import { startGame } from "./start";
import { defineApp } from "./store";

interface SeedState {
    seed: number;
}
const seedGame = defineGame({
    stateVersion: 1,
    initial: (seed: number): SeedState => ({ seed }),
    apply: (_state: SeedState, action: { type: "fail"; amount: number }): never[] => {
        action.amount = 0;
        throw new Error("rules broken on purpose");
    },
    observe: (state: SeedState) => state,
    legalActions: () => [],
    terminal: () => false,
});

describe("app hooks", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();
    let calls: string[] = [];

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        calls = [];
        appHooks.seed = undefined;
        appHooks.inputOpen = undefined;
        appHooks.appState = undefined;
        appHooks.drive = undefined;
        appHooks.started.length = 0;
    });

    /** Starts the game, noting its start hook and each event of its input hook. */
    const launch = () =>
        startGame({
            id: "hooks-test",
            version: "1.2.0",
            title: "Hooks",
            designSize: { width: 100, height: 100 },
            game: seedGame,
            seed: 5,
            start: () => calls.push("start"),
            input: (_app, event) => calls.push(event.type),
        });

    it("change nothing while unset", () => {
        expect(launch().state.seed).toBe(5);
        expect(calls).toEqual(["start"]);
    });

    it("choose the seed over the configured one, or leave it", () => {
        appHooks.seed = () => 77;
        expect(launch().host.seed).toBe(77);
        appHooks.seed = () => undefined;
        expect(launch().host.seed).toBe(5);
    });

    it("get the game before its start hook, and one that throws stops nothing", () => {
        const seeds: number[] = [];
        appHooks.started.push(() => {
            throw new Error("hook broken on purpose");
        });
        appHooks.started.push((app) => {
            calls.push("started");
            seeds.push(app.host.seed);
        });
        launch();
        expect(calls).toEqual(["started", "start"]);
        expect(seeds).toEqual([5]);
    });

    it("lay a first state over the app store's, unless a hot reload carries one", () => {
        const store = defineApp({ initial: () => ({ screen: "title", page: 1 }), apply: () => undefined });
        const start = () => startGame({ id: "hooks-test", title: "Hooks", designSize: { width: 1, height: 1 }, game: seedGame, app: store });
        appHooks.appState = () => ({ screen: "play" });
        start();
        expect(store.state).toEqual({ screen: "play", page: 1 });
        fake.carried = fake.save();
        appHooks.appState = () => ({ screen: "other" });
        start();
        expect(store.state).toEqual({ screen: "play", page: 1 });
    });

    it("run the frame's ticks in place of the clock's", () => {
        const tickGame = defineGame({
            stateVersion: 1,
            tickRate: 10,
            initial: () => ({ ticks: 0 }),
            apply: (state: { ticks: number }, action: { type: "tick" }): never[] => {
                state.ticks += action.type.length > 0 ? 1 : 0;
                return [];
            },
            observe: (state: { ticks: number }) => state,
            legalActions: () => [],
            terminal: () => false,
        });
        const app = startGame({ id: "hooks-test", title: "Hooks", designSize: { width: 1, height: 1 }, game: tickGame });
        appHooks.drive = (driven, batch) => {
            if (batch.ticks > 0) {
                driven.tick();
            }
        };
        fake.runFrame({ ticks: 3 });
        expect(app.state.ticks).toBe(1);
        appHooks.drive = undefined;
        fake.runFrame({ ticks: 3 });
        expect(app.state.ticks).toBe(4);
    });

    it("shut the player's input out, and nothing else", () => {
        let open = false;
        appHooks.inputOpen = () => open;
        launch();
        calls = [];
        fake.held.add("left");
        const events = [
            { type: "actionPressed", action: "left" },
            { type: "pointerDown" },
            { type: "pointerUp" },
            { type: "resize" },
            { type: "foregrounded" },
        ] as const;
        fake.runFrame({ events: [...events] });
        expect(calls).toEqual(["resize", "foregrounded"]);
        expect(input.held("left")).toBe(false);
        open = true;
        calls = [];
        fake.runFrame({ events: [...events] });
        expect(calls).toEqual(["actionPressed", "pointerDown", "pointerUp", "resize", "foregrounded"]);
        expect(input.held("left")).toBe(true);
    });
});

describe("app game", () => {
    it("keeps the last failure whole, its action as it was given", () => {
        const fake = installFakeNatives();
        const app = startGame({
            id: "failure-test",
            version: "1.2.0",
            title: "Failure",
            designSize: { width: 100, height: 100 },
            game: seedGame,
            seed: 5,
        });
        expect(app.lastFailure).toBe(undefined);
        app.dispatch({ type: "fail", amount: 3 });
        const failure = app.lastFailure;
        expect(failure?.action).toEqual({ type: "fail", amount: 3 });
        expect(failure?.error).toBe("rules broken on purpose");
        expect(failure?.seed).toBe(5);
        expect((failure?.traceback ?? "").length > 0).toBe(true);
        expect(cogs_native.app_build_info().gameVersion).toBe("1.2.0");
        fake.restore();
    });
});
