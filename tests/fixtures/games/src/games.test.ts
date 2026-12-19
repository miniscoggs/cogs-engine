import {
    clonePlain,
    GameHost,
    parsePlain,
    parseReplay,
    replayStateText,
    runReplay,
    serialisePlain,
    serialiseReplay,
} from "@cogs/engine";
import type { GameReplay } from "@cogs/engine";
import { defineGame } from "@cogs/engine/rules";
import { describe, expect, it } from "@cogs/engine/testing";

import { cardsGame } from "./rules/cards";
import { runnerGame } from "./rules/runner";
import type { RunnerAction, RunnerEvent, RunnerState } from "./rules/runner";

/**
 * Plays a fixed script on a runner host: ticks with boosts between them.
 *
 * @param host - A fresh runner host.
 * @param ticks - How many ticks to run.
 * @returns Every stamped event the host handed out, in order.
 */
function playRunner(host: GameHost<RunnerState, RunnerAction, RunnerEvent, RunnerState>, ticks: number): unknown[] {
    const events: unknown[] = [];
    for (let tick = 1; tick <= ticks; tick++) {
        const ticked = host.tick();
        expect(ticked.ok).toBe(true);
        if (ticked.ok) {
            events.push(...ticked.events);
        }
        if (tick % 7 === 0) {
            const boosted = host.dispatch({ type: "boost", amount: 1 }, tick * 0.1);
            expect(boosted.ok).toBe(true);
            if (boosted.ok) {
                events.push(...boosted.events);
            }
        }
    }
    return events;
}

describe("defineGame", () => {
    it("fills in its defaults and checks tickRate", () => {
        expect(cardsGame.onStateVersionChange).toBe("restart");
        expect(runnerGame.onStateVersionChange).toBe("replay");
        expect(() => defineGame({
            stateVersion: 1,
            tickRate: 2.5,
            initial: () => ({ count: 0 }),
            apply: (state: { count: number }, action: { type: "tick" }): string[] => [action.type, tostring(state.count)],
            observe: (state: { count: number }) => state,
            legalActions: () => [],
            terminal: () => false,
        })).toThrow("tickRate");
    });

    it("refuses a real-time game whose actions have no tick", () => {
        const missingTick = () =>
            // @ts-expect-error -- a real-time game's actions must include { type: "tick" }
            defineGame({
            stateVersion: 1,
            tickRate: 10,
            initial: () => ({ count: 0 }),
            apply: (state: { count: number }, action: { type: "jump" }): string[] => [action.type, tostring(state.count)],
            observe: (state: { count: number }) => state,
            legalActions: () => [],
            terminal: () => false,
        });
        expect(typeof missingTick).toBe("function");
    });
});

describe("turn-based host", () => {
    it("stamps events with increasing sequence numbers and no tick", () => {
        const host = new GameHost(cardsGame, 11);
        const first = host.dispatch({ type: "draw", player: 0 }, 1);
        const second = host.dispatch({ type: "draw", player: 1 }, 2);
        const third = host.dispatch({ type: "discard", player: 0 }, 3);
        if (!first.ok || !second.ok || !third.ok) {
            error("a legal action failed");
        }
        const stamped = [...first.events, ...second.events, ...third.events];
        expect(stamped.map((entry) => entry.sequence)).toEqual([1, 2, 3]);
        expect(stamped[0]?.tick).toBe(undefined);
        expect(stamped[2]?.event.type).toBe("discarded");
        expect(host.log).toHaveLength(3);
        expect(host.log[1]).toEqual({ action: { type: "draw", player: 1 }, playTime: 2 });
    });

    it("rolls a throwing action back and reports it", () => {
        const host = new GameHost(cardsGame, 11);
        host.dispatch({ type: "draw", player: 0 }, 1);
        const before = clonePlain(host.state);
        const failed = host.dispatch({ type: "fumble" }, 2);
        expect(failed.ok).toBe(false);
        if (failed.ok) {
            return;
        }
        expect(failed.failure.error).toBe("fumbled the deck");
        expect(failed.failure.action).toEqual({ type: "fumble" });
        expect(failed.failure.seed).toBe(11);
        expect(failed.failure.tick).toBe(undefined);
        expect(host.state).toEqual(before);
        expect(host.log).toHaveLength(1);
        const next = host.dispatch({ type: "draw", player: 1 }, 3);
        expect(next.ok && next.events[0]?.sequence).toBe(2);
    });

    it("has no clock", () => {
        const host = new GameHost(cardsGame, 1);
        expect(() => host.tick()).toThrow("no clock");
    });
});

describe("real-time host", () => {
    it("stamps events with the tick and logs actions with tick and play time", () => {
        const host = new GameHost(runnerGame, 4);
        playRunner(host, 14);
        expect(host.ticks).toBe(14);
        expect(host.log[0]).toEqual({ action: { type: "boost", amount: 1 }, tick: 7, playTime: 7 * 0.1 });
        const boosted = host.dispatch({ type: "boost", amount: 2 }, 1.5);
        expect(boosted.ok && boosted.events[0]?.tick).toBe(14);
        expect(() => host.dispatch({ type: "tick" }, 0)).toThrow("GameHost.tick");
    });

    it("rolls a throwing action back through the snapshot and the actions since it", () => {
        const host = new GameHost(runnerGame, 4);
        playRunner(host, 25); // snapshots at ticks 10 and 20, a boost at 21 since
        const before = clonePlain(host.state);
        const failed = host.dispatch({ type: "stumble" }, 2.5);
        expect(failed.ok).toBe(false);
        expect(!failed.ok && failed.failure.tick).toBe(25);
        expect(host.state).toEqual(before);
        expect(host.ticks).toBe(25);
    });

    it("rolls a throwing tick back without counting it", () => {
        const host = new GameHost(runnerGame, 9, { snapshotInterval: 4 });
        playRunner(host, 6);
        host.dispatch({ type: "arm" }, 0.6);
        const before = clonePlain(host.state);
        const failed = host.tick();
        expect(!failed.ok && failed.failure.error).toBe("sprang the trap");
        expect(!failed.ok && failed.failure.action).toEqual({ type: "tick" });
        expect(host.state).toEqual(before);
        expect(host.ticks).toBe(6);
    });
});

describe("saved host", () => {
    it("resumes as if it had never stopped, through text", () => {
        const host = new GameHost(runnerGame, 4);
        playRunner(host, 14);
        const saved = parsePlain(serialisePlain(host.save())) as ReturnType<typeof host.save>;
        const resumed = GameHost.resume(runnerGame, saved);
        expect(resumed.state).toEqual(host.state);
        expect(resumed.ticks).toBe(14);
        expect(resumed.log).toEqual(host.log);
        const original = host.dispatch({ type: "boost", amount: 2 }, 1.5);
        const carried = resumed.dispatch({ type: "boost", amount: 2 }, 1.5);
        expect(carried).toEqual(original);
        expect(runReplay(runnerGame, resumed.toReplay()).state).toEqual(resumed.state);
    });

    it("rolls back to the state it resumed from", () => {
        const host = new GameHost(runnerGame, 4);
        playRunner(host, 5);
        const resumed = GameHost.resume(runnerGame, host.save());
        const before = clonePlain(resumed.state);
        expect(resumed.dispatch({ type: "stumble" }, 0.5).ok).toBe(false);
        expect(resumed.state).toEqual(before);
    });

    it("refuses a saved host from another stateVersion", () => {
        const saved = { ...new GameHost(runnerGame, 1).save(), stateVersion: 2 };
        expect(() => GameHost.resume(runnerGame, saved)).toThrow("stateVersion 2");
    });
});

describe("replay", () => {
    it("replays a turn-based game to an equal state and the same events", () => {
        const host = new GameHost(cardsGame, 23);
        const events: unknown[] = [];
        for (const action of [
            { type: "draw", player: 0 },
            { type: "draw", player: 1 },
            { type: "fumble" },
            { type: "discard", player: 0 },
        ] as const) {
            const result = host.dispatch(action, 0);
            if (result.ok) {
                events.push(...result.events);
            }
        }
        const replayed = runReplay(cardsGame, host.toReplay());
        expect(replayed.state).toEqual(host.state);
        expect(replayed.events).toEqual(events);
        expect(replayed.rejections).toHaveLength(0);
    });

    it("replays a real-time game through text to the same state text", () => {
        const host = new GameHost(runnerGame, 5);
        playRunner(host, 33);
        host.dispatch({ type: "stumble" }, 3.3);
        host.tick();
        const text = serialiseReplay(host.toReplay());
        expect(parseReplay(text)).toEqual(host.toReplay());
        expect(replayStateText(runnerGame, text)).toBe(serialisePlain(host.state, "state"));
    });

    it("replays a real-time game to the same events, stamped with the same ticks", () => {
        const host = new GameHost(runnerGame, 5);
        const events = playRunner(host, 40);
        host.dispatch({ type: "stumble" }, 4); // rejected, so not in the recording
        const replayed = runReplay(runnerGame, host.toReplay());
        expect(events.length > 5).toBe(true); // coins and boosts both happened
        expect(replayed.events).toEqual(events);
        expect(replayed.state).toEqual(host.state);
        expect(replayed.rejections).toHaveLength(0);
        expect(replayed.stopped).toBe(false);
    });

    it("stops at a rejected tick, which the clock cannot pass", () => {
        // not a recording a host could make: the armed trap rejects every tick after the sixth
        const replay: GameReplay<RunnerAction> = {
            seed: 9,
            stateVersion: 3,
            ticks: 10,
            actions: [{ action: { type: "arm" }, tick: 6, playTime: 0.6 }],
        };
        const replayed = runReplay(runnerGame, replay);
        expect(replayed.stopped).toBe(true);
        expect(replayed.rejections).toHaveLength(1);
        expect(replayed.rejections[0]?.error).toBe("sprang the trap");
        expect(replayed.rejections[0]?.tick).toBe(6);
        expect(replayed.state.trapArmed).toBe(true);
    });

    it("skips rejected actions, or stops at the first with stopAtRejection", () => {
        const replay = {
            seed: 23,
            stateVersion: 1,
            actions: [
                { action: { type: "draw", player: 0 }, playTime: 0 },
                { action: { type: "draw", player: 0 }, playTime: 1 },
                { action: { type: "draw", player: 1 }, playTime: 2 },
            ],
        } as const;
        const skipped = runReplay(cardsGame, { ...replay, actions: [...replay.actions] });
        expect(skipped.rejections).toHaveLength(1);
        expect(skipped.rejections[0]?.error).toBe("not this player's turn");
        expect(skipped.events).toHaveLength(2);
        const stopped = runReplay(cardsGame, { ...replay, actions: [...replay.actions] }, { stopAtRejection: true });
        expect(stopped.stopped).toBe(true);
        expect(stopped.events).toHaveLength(1);
        expect(stopped.state.hands[1]).toHaveLength(0);
    });

    it("refuses a replay recorded with another stateVersion", () => {
        expect(() => runReplay(runnerGame, { seed: 1, stateVersion: 2, actions: [] })).toThrow("stateVersion 2");
    });
});

describe("snapshot", () => {
    it("round-trips a game's state through text", () => {
        const host = new GameHost(runnerGame, 8);
        playRunner(host, 20);
        const text = serialisePlain(host.state, "state");
        const parsed = parsePlain(text) as RunnerState;
        expect(parsed).toEqual(host.state);
        expect(math.type(parsed.wobble)).toBe("float");
        expect(math.type(parsed.position)).toBe("integer");
        expect(serialisePlain(parsed, "state")).toBe(text);
    });
});
