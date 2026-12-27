import { GameHost, parsePlain, serialisePlain, serialiseReplay } from "../game";
import type { GameFailure, GameReplay } from "../game";
import { defineGame } from "../rules";
import type { GameAction } from "../rules";
import { definePersisted, identifyGame } from "../storage/persisted";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { replayFile } from "./replay_file";
import { failureError } from "./report";
import type { GameReport } from "./report";

interface StairState {
    height: number;
    ticks: number;
}
type StairAction = { type: "tick" } | { type: "climb"; steps: number } | { type: "trip" };

const stairGame = defineGame({
    stateVersion: 1,
    tickRate: 10,
    initial: (seed: number): StairState => ({ height: seed, ticks: 0 }),
    apply: (state: StairState, action: StairAction): never[] => {
        if (action.type === "tick") {
            state.ticks++;
        } else if (action.type === "climb") {
            state.height += action.steps * (state.ticks + 1);
        } else if (state.ticks >= 3) {
            throw new Error("tripped");
        }
        return [];
    },
    observe: (state: StairState) => state,
    legalActions: () => [],
    terminal: () => false,
});
/** The same with its fault mended. */
const mendedGame: typeof stairGame = {
    ...stairGame,
    apply: (state, action) => (action.type === "trip" ? [] : stairGame.apply(state, action)),
};
const cheatGame: typeof stairGame = {
    ...stairGame,
    extensions: {
        cheat: (state) => {
            state.height = 99;
            return [];
        },
    },
};

describe("replaying a file", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        identifyGame("stairs", "0.0.0");
    });

    /** Climbs, trips at tick 3 and climbs on; returns the host and the failure. */
    const play = () => {
        const host = new GameHost(stairGame, 5);
        host.dispatch({ type: "climb", steps: 1 }, 0);
        host.tick();
        host.tick();
        host.tick();
        const tripped = host.dispatch({ type: "trip" }, 0.3);
        host.dispatch({ type: "climb", steps: 2 }, 0.3);
        host.tick();
        return { host, failure: tripped.ok ? undefined : tripped.failure };
    };

    /**
     * Returns a report's text.
     *
     * @param replay - Its recording.
     * @param state - The state it says the game ended in.
     * @param failure - What the rules threw on, if anything.
     */
    const reportText = (replay: GameReplay<StairAction>, state: StairState, failure?: GameFailure<GameAction>) => {
        const report: GameReport = {
            reason: "test",
            build: cogs_native.app_build_info(),
            replay,
            tick: replay.ticks,
            stateHash: cogs_native.storage_checksum(serialisePlain(state, "state")),
            devOnly: replay.devOnly ?? false,
            error: failure === undefined ? undefined : failureError(failure),
        };
        definePersisted({ kind: "report", name: "reports/test", schema: 1, defaults: report }).save(report);
        return fake.files.get("reports/test.json") ?? "";
    };

    it("gives the final state of a bare replay", () => {
        const { host } = play();
        expect(replayFile(stairGame, serialiseReplay(host.toReplay()))).toBe(serialisePlain(host.state, "state"));
    });

    it("passes a report only when the state is the one it holds", () => {
        const { host } = play();
        expect(replayFile(stairGame, reportText(host.toReplay(), host.state))).toBe(true);
        const altered = host.toReplay();
        altered.actions.pop();
        expect(replayFile(stairGame, reportText(altered, host.state))).toBe(false);
    });

    it("checks a report the engine wrote itself at its snapshot, not at its end", () => {
        const { host } = play();
        const replay = host.toReplay();
        const report = parsePlain(reportText(replay, { height: 6, ticks: 3 })) as { data: GameReport };
        const text = (logLength: number) => {
            const data: GameReport = { ...report.data, snapshot: { state: { height: 6, ticks: 3 }, tick: 3, logLength } };
            definePersisted({ kind: "report", name: "reports/test", schema: 1, defaults: data }).save(data);
            return fake.files.get("reports/test.json") ?? "";
        };
        expect(replayFile(stairGame, reportText(replay, { height: 6, ticks: 3 }))).toBe(false);
        expect(replayFile(stairGame, text(1))).toBe(true);
        expect(replayFile(stairGame, text(2))).toBe(false); // the climb at the same tick came after it
    });

    it("tries the failing action where it failed, not where the report ends", () => {
        const { host, failure } = play();
        const text = reportText(host.toReplay(), host.state, failure);
        expect(replayFile(stairGame, text)).toBe(true);
        expect(replayFile(stairGame, text, { expectFixed: true })).toBe(false);
        expect(replayFile(mendedGame, text, { expectFixed: true })).toBe(true);
        // at the end of a recording cut to its first tick the action would not fail yet
        const early = { ...host.toReplay(), actions: host.toReplay().actions.slice(0, 1), ticks: 1 };
        const cut = reportText(early, { height: 6, ticks: 1 }, failure);
        expect(replayFile(stairGame, cut)).toBe(true);
        expect(replayFile(mendedGame, cut, { expectFixed: true })).toBe(false);
    });

    it("cannot call a report fixed that has no failing action", () => {
        const { host } = play();
        expect(replayFile(stairGame, reportText(host.toReplay(), host.state), { expectFixed: true })).toBe(false);
    });

    it("refuses a report whose extension actions the game does not have", () => {
        const host = new GameHost(cheatGame, 5);
        host.dispatch({ type: "cheat.fly" } as unknown as StairAction, 0);
        const text = reportText(host.toReplay(), host.state);
        expect(replayFile(cheatGame, text)).toBe(true);
        expect(replayFile(stairGame, text)).toBe(false);
    });
});
