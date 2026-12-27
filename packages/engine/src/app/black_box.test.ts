import { parsePlain, savedAt, serialisePlain } from "../game";
import { defineGame } from "../rules";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { startGame } from "./start";

interface LampState {
    lit: number;
    ticks: number;
}
type LampAction = { type: "light"; amount: number } | { type: "smash" };

const lampGame = defineGame({
    stateVersion: 4,
    tickRate: 10,
    initial: (seed: number): LampState => ({ lit: seed, ticks: 0 }),
    apply: (state: LampState, action: LampAction | { type: "tick" }): never[] => {
        if (action.type === "tick") {
            state.ticks++;
        } else if (action.type === "light") {
            state.lit += action.amount;
        } else {
            throw new Error("smashed on purpose");
        }
        return [];
    },
    observe: (state: LampState) => state,
    legalActions: () => [],
    terminal: () => false,
    extensions: {
        cheat: (state: LampState) => {
            state.lit = 100;
            return [];
        },
    },
});
const turnGame = { ...lampGame };
delete (turnGame as { tickRate?: number }).tickRate; // an undefined in the spread would leave it

describe("the black box", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
    });

    /**
     * Starts a game.
     *
     * @param game - The game.
     */
    const launch = (game = lampGame) =>
        startGame({ id: "lamp", title: "Lamp", designSize: { width: 100, height: 100 }, game, seed: 5 });
    /** Returns the replay the box holds. */
    const boxReplay = (): unknown => {
        const box = fake.blackBox;
        return {
            seed: parsePlain(box?.seed ?? ""),
            stateVersion: box?.stateVersion,
            actions: box?.actions.map((entry) => parsePlain(entry)),
            ticks: box?.realTime === true ? box.ticks : undefined,
            devOnly: box?.devOnly === true ? true : undefined,
        };
    };
    /** Plays a second and a half with three actions, the last after the snapshot at a second. */
    const play = () => {
        const app = launch();
        app.dispatch({ type: "light", amount: 1 });
        fake.runFrame({ ticks: 10 });
        app.dispatch({ type: "light", amount: 2 });
        fake.runFrame({ ticks: 5 });
        app.dispatch({ type: "light", amount: 3 });
        return app;
    };

    it("holds the game from its start, before anything was played", () => {
        const app = launch();
        expect(boxReplay()).toEqual(app.host.toReplay());
        expect(fake.blackBox?.snapshot).toEqual({ state: serialisePlain(app.state), ticks: 0, logLength: 0 });
    });

    it("gathers actions and ticks", () => {
        const app = play();
        expect(app.host.toReplay().actions).toHaveLength(3);
        expect(boxReplay()).toEqual(app.host.toReplay());
    });

    it("keeps only the last snapshot, taken no more often than the host takes one", () => {
        const native = cogs_native as unknown as { black_box_snapshot: (this: void, ...args: unknown[]) => void };
        const keep = native.black_box_snapshot;
        let count = 0;
        native.black_box_snapshot = (...args) => {
            count++;
            keep(...args);
        };
        const app = play();
        expect(count).toBe(2);
        expect(fake.blackBox?.snapshot).toEqual({ state: '{"lit":6,"ticks":10}', ticks: 10, logLength: 1 });
        fake.runFrame({ ticks: 5 });
        expect(count).toBe(3);
        expect(fake.blackBox?.snapshot).toEqual({ state: serialisePlain(app.state), ticks: 20, logLength: 3 });
    });

    it("has the state before the last action in a turn-based game", () => {
        const app = launch(turnGame);
        app.dispatch({ type: "light", amount: 1 });
        app.dispatch({ type: "light", amount: 2 });
        expect(boxReplay()).toEqual(app.host.toReplay());
        expect(fake.blackBox?.snapshot).toEqual({ state: '{"lit":6,"ticks":0}', ticks: 0, logLength: 1 });
    });

    it("leaves out what the rules threw on", () => {
        const app = play();
        app.dispatch({ type: "smash" });
        expect(boxReplay()).toEqual(app.host.toReplay());
        expect(app.host.log).toHaveLength(3);
    });

    it("equals the host's replay after a rollback, and as the game is played on", () => {
        const app = play();
        app.host.rollBack();
        expect(app.host.ticks).toBe(10);
        expect(boxReplay()).toEqual(app.host.toReplay());
        expect(fake.blackBox?.snapshot).toEqual({ state: '{"lit":6,"ticks":10}', ticks: 10, logLength: 1 });
        app.dispatch({ type: "light", amount: 9 });
        fake.runFrame({ ticks: 1 });
        expect(boxReplay()).toEqual(app.host.toReplay());
    });

    it("equals the host's replay after another game is restored", () => {
        const app = play();
        app.host.restore({
            seed: 8,
            stateVersion: 4,
            state: { lit: 9, ticks: 2 },
            ticks: 2,
            sequence: 0,
            actions: [{ action: { type: "light", amount: 1 }, tick: 1, playTime: 0.1 }],
        });
        expect(boxReplay()).toEqual(app.host.toReplay());
        expect(fake.blackBox?.snapshot).toEqual({ state: '{"lit":9,"ticks":2}', ticks: 2, logLength: 1 });
    });

    it("equals the host's replay after a rewind", () => {
        const app = launch();
        const start = app.host.takeSnapshot();
        app.dispatch({ type: "light", amount: 1 });
        fake.runFrame({ ticks: 12 });
        app.dispatch({ type: "light", amount: 2 });
        app.host.restore(savedAt(app.host.game, app.host.toReplay(), start, 7));
        expect(app.host.ticks).toBe(7);
        expect(boxReplay()).toEqual(app.host.toReplay());
        expect(fake.blackBox?.snapshot?.ticks).toBe(7);
    });

    it("follows the game a hot reload carries over", () => {
        const replay = play().host.toReplay();
        const carried = fake.save();
        fake.restore();
        fake = installFakeNatives();
        fake.carried = carried;
        launch();
        expect(boxReplay()).toEqual(replay);
    });

    it("says when an action needs one of the game's extensions, until a rollback drops it", () => {
        const app = launch();
        app.dispatch({ type: "cheat.win" } as unknown as LampAction);
        expect(fake.blackBox?.devOnly).toBe(true);
        app.host.rollBack();
        expect(fake.blackBox?.devOnly).toBe(false);
        expect(boxReplay()).toEqual(app.host.toReplay());
    });
});
