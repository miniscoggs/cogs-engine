// the testing library first: it fakes the natives that state.ts needs as it loads
import { describe, expect, fakeDisplays, installFakeNatives, it } from "../../testing";

import { appHooks } from "../../app/hooks";
import { startGame } from "../../app/start";
import { defineApp } from "../../app/store";
import { defineGame } from "../../rules";
import { readStateValue, stateDisplay } from "./state";

// taken as they load, since other tests empty the hooks
const started = [...appHooks.started];

const treeGame = defineGame({
    stateVersion: 1,
    initial: () => ({
        board: { name: "axle", open: true, rows: [[1.5], []] },
        many: Array.from({ length: 120 }, (_, index) => index),
    }),
    apply: (): never[] => [],
    observe: (state) => state,
    legalActions: () => [],
    terminal: () => false,
});

describe("the state display", () => {
    /** Draws the display of a new game, with or without app state. */
    const drawState = (withApp: boolean) => {
        const fake = installFakeNatives();
        stateDisplay.drawGameValue = readStateValue; // the edit tools, tested in this bundle too, change it
        appHooks.started.length = 0;
        appHooks.started.push(...started);
        startGame({
            id: "state-display-test",
            title: "State",
            designSize: { width: 100, height: 100 },
            game: treeGame,
            seed: 1,
            app: withApp ? defineApp({ initial: () => ({ screen: "menu" }), apply: () => undefined }) : undefined,
        });
        const items = fakeDisplays.draw("state");
        appHooks.started.length = 0;
        fake.restore();
        return items;
    };

    it("draws nested tables as nodes with their sizes, and values as rows", () => {
        const labels = drawState(true).map(({ label }) => label);
        expect(labels.slice(0, 9)).toEqual([
            "Game state",
            "board (3)###board",
            "name: \"axle\"",
            "open: true",
            "rows (2)###rows",
            "[0] (1)###[0]",
            "[0]: 1.5",
            "[1] (0)###[1]",
            "many (120)###many",
        ]);
        expect(labels.slice(-2)).toEqual(["App state", "screen: \"menu\""]);
    });

    it("shows the first 100 of an array and how many more there are", () => {
        const labels = drawState(true).map(({ label }) => label);
        expect(labels.includes("[99]: 99")).toBe(true);
        expect(labels.includes("[100]: 100")).toBe(false);
        expect(labels.includes("... and 20 more")).toBe(true);
    });

    it("says when the game has no app state", () => {
        const labels = drawState(false).map(({ label }) => label);
        expect(labels.slice(-2)).toEqual(["App state", "none"]);
    });
});
