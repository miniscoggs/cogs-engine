// the testing library first: it fakes the natives that log.ts needs as it loads
import { describe, expect, fakeDisplays, installFakeNatives, it } from "../../testing";

import { appHooks } from "../../app/hooks";
import { startGame } from "../../app/start";
import { defineGame } from "../../rules";
import "./log";

// taken as they load, since other tests empty the hooks
const started = [...appHooks.started];

type LogAction = { type: "add"; amount: number } | { type: "break" };

const logGame = defineGame({
    stateVersion: 1,
    initial: () => ({ total: 0 }),
    apply: (state, action: LogAction): { type: "added"; total: number }[] => {
        if (action.type === "break") {
            throw new Error("rules broken on purpose");
        }
        state.total += action.amount;
        return [{ type: "added", total: state.total }];
    },
    observe: (state) => state,
    legalActions: () => [],
    terminal: () => false,
});

describe("the log display", () => {
    /** Starts a game that the display records, and hands it to the test. */
    const withGame = (test: (dispatch: (action: LogAction) => void) => void) => {
        const fake = installFakeNatives();
        appHooks.started.length = 0;
        appHooks.started.push(...started);
        const app = startGame({ id: "log-display-test", title: "Log", designSize: { width: 100, height: 100 }, game: logGame, seed: 1 });
        appHooks.started.length = 0;
        test((action) => app.dispatch(action));
        fake.restore();
    };

    /** The table's cells, a row of text to each entry. */
    const rows = (items: ReturnType<typeof fakeDisplays.draw>): string[] => {
        const cells = items.slice(items.findIndex(({ call }) => call === "tableHeaders") + 1).map(({ label }) => label);
        const found: string[] = [];
        for (let index = 0; index < cells.length; index += 4) {
            found.push(cells.slice(index, index + 4).join(" | "));
        }
        return found;
    };

    it("lists actions, their events and rejections, newest first", () => {
        withGame((dispatch) => {
            dispatch({ type: "add", amount: 2 });
            dispatch({ type: "break" });
            expect(rows(fakeDisplays.draw("log"))).toEqual([
                "- | rejected | break | rules broken on purpose",
                "- | event | added | {\"total\":2}",
                "- | action | add | {\"amount\":2}",
            ]);
        });
    });

    it("shows the newest 200, filtered by type from the last 1,000", () => {
        withGame((dispatch) => {
            dispatch({ type: "break" });
            for (let count = 0; count < 150; count++) {
                dispatch({ type: "add", amount: 1 });
            }
            expect(rows(fakeDisplays.draw("log")).length).toBe(200);
            expect(rows(fakeDisplays.set("log", "filter", "REJ")).length).toBe(0);
            expect(rows(fakeDisplays.set("log", "filter", "BRE"))).toEqual(["- | rejected | break | rules broken on purpose"]);
            for (let count = 0; count < 350; count++) {
                dispatch({ type: "add", amount: 1 });
            }
            const items = fakeDisplays.draw("log");
            expect(rows(items).length).toBe(0); // the rejection is past the 1,000 kept
            const all = fakeDisplays.set("log", "filter", "add");
            expect(all.some(({ label }) => label === "200 of 1000, newest first")).toBe(true);
        });
    });

    it("holds the list still while not following", () => {
        withGame((dispatch) => {
            dispatch({ type: "add", amount: 1 });
            fakeDisplays.set("log", "follow", false);
            dispatch({ type: "add", amount: 1 });
            // the fake hands a control back what it was given, so follow stays off
            expect(rows(fakeDisplays.draw("log")).length).toBe(2);
            expect(rows(fakeDisplays.set("log", "follow", true)).length).toBe(4);
        });
    });
});
