// the testing library first: it fakes the natives that edit.ts needs as it loads
import { describe, expect, fakeConsole, fakeDisplays, installFakeNatives, it } from "../../testing";

import { appHooks } from "../../app/hooks";
import { startGame } from "../../app/start";
import { defineApp } from "../../app/store";
import { checkPlain } from "../../game/plain_data";
import { serialisePlain } from "../../game/plain_text";
import { runReplay } from "../../game/replay";
import { defineGame } from "../../rules";
import { dispatchDebug, installDebugActions } from "../actions";
import { stateDisplay } from "../displays/state";
import "./edit";
import { setValue } from "./set_value";

// taken as they load, since other tests change the hooks and the display
const started = [...appHooks.started];
const editValue = stateDisplay.drawGameValue;

const makeGame = () =>
    defineGame({
        stateVersion: 1,
        initial: () => ({
            score: 3,
            speed: 1.5,
            open: false,
            name: "axle",
            cogs: [{ lane: 0 }, { lane: 1 }, { lane: 2 }],
            "dotted.key": 1,
        }),
        apply: (): never[] => [],
        observe: (state) => state,
        legalActions: () => [],
        terminal: () => false,
    });

/** Runs a game that the edit tools act on. */
const withApp = (work: (app: ReturnType<typeof start>) => void) => {
    const fake = installFakeNatives();
    const drawn = stateDisplay.drawGameValue;
    stateDisplay.drawGameValue = editValue;
    appHooks.started.length = 0;
    appHooks.started.push(...started);
    const app = start();
    appHooks.started.length = 0;
    work(app);
    stateDisplay.drawGameValue = drawn;
    fake.restore();
};

const start = () =>
    startGame({
        id: "edit-test",
        title: "Edit",
        designSize: { width: 100, height: 100 },
        game: makeGame(),
        seed: 1,
        app: defineApp({ initial: () => ({ screen: "menu" }), apply: () => undefined }),
    });

describe("debug.set", () => {
    it("changes a value of each type, logged as an action that replays", () => {
        withApp((app) => {
            expect(dispatchDebug(setValue, { path: "cogs.2.lane", value: 7 })).toBe(true);
            expect(dispatchDebug(setValue, { path: "open", value: true })).toBe(true);
            expect(dispatchDebug(setValue, { path: "name", value: "" })).toBe(true);
            expect(app.state.cogs).toEqual([{ lane: 0 }, { lane: 1 }, { lane: 7 }]);
            expect([app.state.open, app.state.name]).toEqual([true, ""]);
            checkPlain(app.state, "state");
            const game = makeGame();
            installDebugActions(game);
            const replayed = runReplay(game, app.host.toReplay()).state;
            expect(serialisePlain(replayed)).toBe(serialisePlain(app.state));
        });
    });

    it("keeps an integer an integer and a float a float", () => {
        withApp((app) => {
            dispatchDebug(setValue, { path: "score", value: 8 / 2 });
            dispatchDebug(setValue, { path: "speed", value: 2 });
            expect(serialisePlain([app.state.score, app.state.speed])).toBe("[4,2.0]");
        });
    });

    it("refuses another type, a table and a missing path", () => {
        withApp((app) => {
            const before = serialisePlain(app.state);
            const refusal = (path: string, value: number | string) => {
                expect(dispatchDebug(setValue, { path, value })).toBe(false);
                return app.lastFailure?.error;
            };
            expect(refusal("score", "4")).toBe("'score' is a number, not a string");
            expect(refusal("cogs.0", 4)).toBe("'cogs.0' is a table: set the values in it");
            expect(refusal("cogs.3.lane", 4)).toBe("the state has no 'cogs.3.lane'");
            expect(refusal("score.more", 4)).toBe("the state has no 'score.more'");
            expect(refusal("", 4)).toBe("the state has no ''");
            expect(serialisePlain(app.state)).toBe(before);
            expect(app.host.log).toHaveLength(0);
        });
    });
});

describe("the set command", () => {
    it("reads the value by the type of the one it replaces", () => {
        withApp((app) => {
            expect(fakeConsole.run("set score 40")).toEqual(["score is now 40"]);
            expect(fakeConsole.run("set open on")).toEqual(["open is now true"]);
            expect(fakeConsole.run("set name two words")).toEqual(['name is now "two words"']);
            expect(app.host.log[0]?.action).toEqual({ type: "debug.set", path: "score", value: 40 });
        });
    });

    it("says what is wrong and dispatches nothing", () => {
        withApp((app) => {
            expect(fakeConsole.run("set score lots")).toEqual(["set: 'lots' is not a number"]);
            expect(fakeConsole.run("set score 1e999")).toEqual(["set: 'score' must be a finite number"]);
            expect(fakeConsole.run("set open 1")).toEqual(["set: '1' is not a boolean"]);
            expect(fakeConsole.run("set lives 1")).toHaveLength(2); // not a path, so the console refuses it
            expect(app.host.log).toHaveLength(0);
            expect(app.lastFailure === undefined).toBe(true);
        });
    });

    it("completes paths from the state", () => {
        withApp(() => {
            expect(fakeConsole.complete("set cogs.1")).toEqual(["cogs.1.lane"]);
            expect(fakeConsole.complete("set S")).toEqual(["score", "speed"]);
            expect(fakeConsole.complete("set c")).toEqual(["cogs.0.lane", "cogs.1.lane", "cogs.2.lane"]);
        });
    });
});

describe("the state display, edited", () => {
    it("has a control for each type, and none for the app's state", () => {
        withApp(() => {
            const controls = fakeDisplays
                .draw("state")
                .filter(({ call }) => call !== "treeNode" && call !== "collapsingHeader")
                .map(({ call, label }) => `${call} ${label}`);
            expect(controls).toEqual([
                "dragNumber lane",
                "dragNumber lane",
                "dragNumber lane",
                "text dotted.key: 1",
                "inputText name",
                "checkbox open",
                "dragNumber score",
                "dragNumber speed",
                "text screen: \"menu\"",
            ]);
        });
    });

    it("dispatches each edit", () => {
        withApp((app) => {
            fakeDisplays.set("state", "score", 9);
            fakeDisplays.set("state", "[1] (1)###[1]/lane", 5);
            fakeDisplays.set("state", "open", true);
            expect([app.state.score, app.state.cogs[1]?.lane, app.state.open]).toEqual([9, 5, true]);
            expect(app.host.log.map(({ action }) => action)).toEqual([
                { type: "debug.set", path: "score", value: 9 },
                { type: "debug.set", path: "cogs.1.lane", value: 5 },
                { type: "debug.set", path: "open", value: true },
            ]);
        });
    });
});
