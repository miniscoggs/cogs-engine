// the testing library first: it fakes the natives that actions.ts needs
import { describe, expect, installFakeNatives, it } from "../testing";

import { appHooks } from "../app/hooks";
import { startGame } from "../app/start";
import { GameHost } from "../game";
import { runReplay } from "../game/replay";
import { defineGame } from "../rules";
import { defineDebugAction, dispatchDebug, installDebugActions } from "./actions";

// taken as they load, since other tests empty the hooks
const started = [...appHooks.started];

interface CountState {
    count: number;
}

const makeGame = () =>
    defineGame({
        stateVersion: 1,
        initial: (): CountState => ({ count: 1 }),
        apply: (): { type: "raised"; by: number }[] => [],
        observe: (state) => state,
        legalActions: () => [],
        terminal: () => false,
    });

const raise = defineDebugAction("test_raise", (state: CountState, { by }: { by: number }) => {
    if (by < 0) {
        throw new Error("only up");
    }
    state.count += by;
    return [{ type: "raised", by }];
});

/** Starts a game with the hooks debug code set, and stops faking when the test's work is done. */
const withApp = (work: (app: ReturnType<typeof start>, events: unknown[]) => void) => {
    const fake = installFakeNatives();
    appHooks.started.length = 0;
    appHooks.started.push(...started);
    const events: unknown[] = [];
    const app = start(events);
    appHooks.started.length = 0;
    work(app, events);
    fake.restore();
};

const start = (events: unknown[]) =>
    startGame({
        id: "debug-actions-test",
        title: "Actions",
        designSize: { width: 100, height: 100 },
        game: makeGame(),
        seed: 1,
        gameEvent: (_app, { event }) => events.push(event),
    });

describe("debug actions", () => {
    it("change the running game, hand out their events and are logged", () => {
        withApp((app, events) => {
            expect(dispatchDebug(raise, { by: 4 })).toBe(true);
            expect(app.state).toEqual({ count: 5 });
            expect(events).toEqual([{ type: "raised", by: 4 }]);
            const replay = app.host.toReplay();
            expect(replay.devOnly).toBe(true);
            expect(replay.actions[0]?.action).toEqual({ type: "debug.test_raise", by: 4 });
        });
    });

    it("that throw are rolled back", () => {
        withApp((app) => {
            expect(dispatchDebug(raise, { by: -1 })).toBe(false);
            expect(app.state).toEqual({ count: 1 });
            expect(app.lastFailure?.error).toBe("only up");
        });
    });

    it("replay in a game they are installed in, without startGame", () => {
        withApp((app) => {
            dispatchDebug(raise, { by: 2 });
            const replay = app.host.toReplay();
            const without = runReplay(makeGame(), replay);
            expect(without.rejections).toHaveLength(1);
            const game = makeGame();
            installDebugActions(game);
            expect(runReplay(game, replay).state).toEqual({ count: 3 });
        });
    });

    it("are refused when nothing defined them, or twice under one name", () => {
        const game = makeGame();
        installDebugActions(game);
        const result = new GameHost(game, 1).dispatch({ type: "debug.unheard_of" } as never, 0);
        expect(result.ok ? "" : result.failure.error.split(":")[0]).toBe("unknown action debug.unheard_of");
        expect(() => defineDebugAction("test_raise", () => [])).toThrow("already one of that name");
    });
});
