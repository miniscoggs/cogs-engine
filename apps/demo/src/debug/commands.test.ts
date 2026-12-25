// the testing library first: it fakes the natives that the debug code needs as it loads
import { describe, expect, fakeConsole, fakeDisplays, installFakeNatives, it } from "@cogs/engine/testing";

import { runReplay, serialisePlain, startGame } from "@cogs/engine";
import { installDebugActions } from "@cogs/engine/debug/actions";

import { screens } from "../control/app";
import { cogCatcherGame } from "../rules/cog_catcher";
import { removeCog, spawnCog } from "./actions";
import "./cogs_display";
import "./commands";

/** Runs a game that the debug code acts on, leaving the screens on the menu. */
const withApp = (work: (app: ReturnType<typeof start>) => void) => {
    const fake = installFakeNatives();
    const app = start();
    work(app);
    screens.dispatch({ type: "recover" });
    fake.restore();
};

const start = () =>
    startGame({
        id: "cog-debug-test",
        title: "Debug",
        designSize: { width: 1280, height: 720 },
        game: cogCatcherGame,
        seed: 5,
        app: screens,
    });

describe("Cog Catcher's debug actions", () => {
    it("spawn a cog with the next id and remove one, and replay", () => {
        withApp((app) => {
            expect(app.dispatch({ type: spawnCog.type, lane: 3 } as never)).toBe(true);
            app.dispatch({ type: spawnCog.type, lane: 0 } as never);
            expect(app.state.cogs).toEqual([
                { id: 1, lane: 3, y: 0 },
                { id: 2, lane: 0, y: 0 },
            ]);
            expect(app.dispatch({ type: removeCog.type, id: 1 } as never)).toBe(true);
            expect(app.state.cogs).toEqual([{ id: 2, lane: 0, y: 0 }]);
            expect(app.state.nextId).toBe(3);
            installDebugActions(cogCatcherGame);
            const replayed = runReplay(cogCatcherGame, app.host.toReplay()).state;
            expect(serialisePlain(replayed)).toBe(serialisePlain(app.state));
        });
    });

    it("refuse a lane off the grid, a cog that is not there and a finished game", () => {
        withApp((app) => {
            expect(app.dispatch({ type: spawnCog.type, lane: 5 } as never)).toBe(false);
            expect(app.dispatch({ type: removeCog.type, id: 9 } as never)).toBe(false);
            app.state.phase = "over";
            expect(app.dispatch({ type: spawnCog.type, lane: 1 } as never)).toBe(false);
            expect(app.state.cogs).toEqual([]);
        });
    });
});

describe("Cog Catcher's commands", () => {
    it("spawn and remove cogs, completing lanes and ids", () => {
        withApp((app) => {
            expect(fakeConsole.complete("spawn ")).toEqual(["0", "1", "2", "3", "4"]);
            expect(fakeConsole.run("spawn 1")).toEqual(["spawned a cog in lane 1, 1 in play"]);
            expect(fakeConsole.complete("remove ")).toEqual(["1"]);
            expect(fakeConsole.run("remove 1")).toEqual(["removed cog 1, 0 in play"]);
            expect(app.state.cogs).toEqual([]);
            expect(fakeConsole.run("spawn 7")).toHaveLength(2);
        });
    });

    it("set the score and lives through debug.set", () => {
        withApp((app) => {
            expect(fakeConsole.run("score 12")).toEqual(["score is now 12"]);
            expect(fakeConsole.run("lives 5")).toEqual(["lives is now 5"]);
            expect(fakeConsole.run("score -1")).toEqual(["score must be at least 0"]);
            expect(fakeConsole.run("lives 0")).toEqual(["lives must be at least 1"]);
            expect([app.state.score, app.state.lives]).toEqual([12, 5]);
            expect(app.host.log[0]?.action).toEqual({ type: "debug.set", path: "score", value: 12 });
            app.state.phase = "over";
            expect(fakeConsole.run("lives 2")).toEqual(["lives: the game is over"]);
            expect(fakeConsole.run("spawn 0")).toEqual(["spawn: the game is over"]);
        });
    });

    it("go to each screen by the app's own moves", () => {
        withApp(() => {
            expect(fakeConsole.complete("goto ")).toEqual(["menu", "settings", "controls", "game"]);
            for (const screen of ["controls", "game", "settings", "menu"]) {
                expect(fakeConsole.run(`goto ${screen}`)).toEqual([`on ${screen}`]);
                expect(screens.state).toEqual({ screen, menuOpen: false });
            }
            screens.dispatch({ type: "play" });
            screens.dispatch({ type: "openMenu" });
            fakeConsole.run("goto game");
            expect(screens.state).toEqual({ screen: "game", menuOpen: false });
        });
    });
});

describe("the cogs window", () => {
    it("lists the cogs and spawns and removes them", () => {
        withApp((app) => {
            fakeDisplays.press("cogs", "Spawn 2");
            expect(app.state.cogs).toEqual([{ id: 1, lane: 2, y: 0 }]);
            const texts = fakeDisplays
                .draw("cogs")
                .filter(({ call }) => call === "text")
                .map(({ label }) => label);
            expect(texts).toEqual(["score 0, lives 3, playing", "1", "2", "0"]);
            fakeDisplays.press("cogs", "1/Remove");
            expect(app.state.cogs).toEqual([]);
        });
    });
});
