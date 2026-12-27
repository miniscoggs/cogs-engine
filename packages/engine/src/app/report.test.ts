import { runReplay, serialisePlain } from "../game";
import { defineGame } from "../rules";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { appHooks } from "./hooks";
import { parseReport } from "./report";
import { startGame } from "./start";
import { defineApp } from "./store";

interface TallyState {
    total: number;
    ticks: number;
}
type TallyAction = { type: "add"; amount: number } | { type: "break"; parts: string[] };

const tallyGame = defineGame({
    stateVersion: 3,
    tickRate: 10,
    initial: (seed: number): TallyState => ({ total: seed, ticks: 0 }),
    apply: (state: TallyState, action: TallyAction | { type: "tick" }): never[] => {
        if (action.type === "tick") {
            state.ticks++;
        } else if (action.type === "add") {
            state.total += action.amount;
        } else {
            action.parts.pop();
            throw new Error("rules broken on purpose");
        }
        return [];
    },
    observe: (state: TallyState) => state,
    legalActions: () => [],
    terminal: () => false,
    extensions: {
        cheat: (state: TallyState) => {
            state.total = 1000;
            return [];
        },
    },
});

describe("reports", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        appHooks.seed = undefined;
        appHooks.inputOpen = undefined;
        appHooks.started.length = 0;
    });

    /** Starts the game. */
    const launch = () =>
        startGame({
            id: "report-test",
            version: "1.2.0",
            title: "Report",
            designSize: { width: 100, height: 100 },
            game: tallyGame,
            app: defineApp({ initial: () => ({ screen: "play" }), apply: () => undefined }),
            seed: 5,
        });
    /** Reads a report back from the text stored under a name. */
    const stored = (name: string | undefined) => parseReport(fake.files.get(name ?? "") ?? "");

    it("hold the build, the game from its seed, its final state's hash and the app's state", () => {
        const app = launch();
        app.dispatch({ type: "add", amount: 2 });
        fake.runFrame({ ticks: 3 });
        app.dispatch({ type: "add", amount: 4 });
        const report = stored(fake.report("command"));
        expect(report.reason).toBe("command");
        expect(report.build).toEqual(cogs_native.app_build_info());
        expect(report.replay).toEqual(app.host.toReplay());
        expect(report.replay.seed).toBe(5);
        expect(report.tick).toBe(3);
        expect(report.app).toEqual({ screen: "play" });
        expect(report.devOnly).toBe(false);
        expect(report.error).toBe(undefined);
        const { state } = runReplay(tallyGame, { ...report.replay, actions: app.host.toReplay().actions });
        expect(cogs_native.storage_checksum(serialisePlain(state, "state"))).toBe(report.stateHash);
        expect(state).toEqual({ total: 11, ticks: 3 });
    });

    it("are named by the UTC time and a number, so that none replaces another", () => {
        launch();
        fake.wallTime = 1709251199; // the last second of a leap day
        expect(fake.report("command")).toBe("reports/2024-02-29-235959-1.json");
        expect(fake.report("command")).toBe("reports/2024-02-29-235959-2.json");
        fake.wallTime++;
        expect(fake.report("command")).toBe("reports/2024-03-01-000000-1.json");
        fake.wallTime = 0;
        expect(fake.report("command")).toBe("reports/1970-01-01-000000-1.json");
        fake.wallTime = 1798761599;
        expect(fake.report("command")).toBe("reports/2026-12-31-235959-1.json");
        expect(cogs_native.storage_list("reports").length).toBe(5);
    });

    it("hold the rules' last failure, its action as it was given", () => {
        const app = launch();
        app.dispatch({ type: "add", amount: 2 });
        fake.runFrame({ ticks: 2 });
        app.dispatch({ type: "break", parts: ["bolt", "nut"] });
        const error = stored(fake.report("command")).error;
        expect(error?.what).toBe("game rules: break");
        expect(error?.message).toBe("rules broken on purpose");
        expect(error?.action).toEqual({ type: "break", parts: ["bolt", "nut"] });
        expect(error?.tick).toBe(2);
        expect(error?.logLength).toBe(1);
        expect((error?.traceback ?? "").length > 0).toBe(true);
    });

    it("are about the error given, with the action only when the rules threw it", () => {
        launch().dispatch({ type: "break", parts: [] });
        const rules = stored(fake.report("panel", "game rules: break", "rules broken on purpose", "elsewhere"));
        expect(rules.error?.action).toEqual({ type: "break", parts: [] });
        const other = stored(fake.report("panel", "frame", "a frame broke", "somewhere"));
        expect(other.error).toEqual({ what: "frame", message: "a frame broke", traceback: "somewhere" });
    });

    it("say when the replay needs a build with the game's extensions", () => {
        launch().dispatch({ type: "cheat.win" } as unknown as TallyAction);
        expect(stored(fake.report("command")).devOnly).toBe(true);
    });

    it("of a crash of the last run are named to the game once", () => {
        fake.crashReport = "reports/1970-01-01-000000-1.json";
        expect(launch().crashReport).toBe("reports/1970-01-01-000000-1.json");
        expect(launch().crashReport).toBe(undefined);
    });

    it("are refused when a byte changed, or when they are another kind of file", () => {
        launch();
        const text = fake.files.get(fake.report("command") ?? "") ?? "";
        expect(parseReport(text).replay.seed).toBe(5);
        const [damaged, count] = string.gsub(text, '"seed":5', '"seed":6');
        expect(count).toBe(1);
        expect(() => parseReport(damaged)).toThrow("checksum");
        const [renamed] = string.gsub(text, '"kind":"report"', '"kind":"run"');
        expect(() => parseReport(renamed)).toThrow("kind");
        expect(() => parseReport("{}")).toThrow("no header");
    });
});
