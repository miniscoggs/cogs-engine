import { describe, expect, installFakeNatives, it } from "../../testing";

import { appHooks } from "../../app/hooks";
import { parseReport } from "../../app/report";
import { startGame } from "../../app/start";
import { defineGame } from "../../rules";
import "./auto_report";

// taken as they load, since other tests empty the hooks
const started = [...appHooks.started];

type BreakAction = { type: "break"; message: string };

const breakGame = defineGame({
    stateVersion: 1,
    initial: () => ({ count: 0 }),
    apply: (_state, action: BreakAction): never[] => {
        throw new Error(action.message);
    },
    observe: (state) => state,
    legalActions: () => [],
    terminal: () => false,
});

describe("automatic reports", () => {
    it("are saved once for each message the rules throw, five a session", () => {
        const fake = installFakeNatives();
        appHooks.started.length = 0;
        appHooks.started.push(...started);
        const app = startGame({ id: "auto-report-test", title: "Auto", designSize: { width: 100, height: 100 }, game: breakGame, seed: 1 });
        appHooks.started.length = 0;
        const reports = () => cogs_native.storage_list("reports");

        app.dispatch({ type: "break", message: "first" });
        app.dispatch({ type: "break", message: "first" });
        expect(reports().length).toBe(1);
        app.dispatch({ type: "break", message: "second" });
        const report = parseReport(fake.files.get(reports()[1] ?? "") ?? "");
        expect(report.reason).toBe("rules error");
        expect(report.error?.action).toEqual({ type: "break", message: "second" });
        for (const message of ["third", "fourth", "fifth", "sixth", "seventh"]) {
            app.dispatch({ type: "break", message });
        }
        expect(reports().length).toBe(5);
        fake.restore();
    });
});
