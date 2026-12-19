import { GameHost, runReplay } from "@cogs/engine";
import { describe, expect, it } from "@cogs/engine/testing";

import { greedyAction } from "../bots/greedy";
import { cogCatcherGame, fallPerTick } from "./cog_catcher";
import type { CogCatcherAction, CogCatcherState } from "./cog_catcher";

/**
 * Applies actions straight to a state, bypassing the host, so a test can set the state up.
 *
 * @param state - The state, changed in place.
 * @param action - The action to apply.
 */
function applyTo(state: CogCatcherState, action: CogCatcherAction) {
    return cogCatcherGame.apply(state, action);
}

/**
 * Builds a playing state with no cogs and the next spawn far away.
 *
 * @param changes - Fields to override.
 */
function quietState(changes: Partial<CogCatcherState> = {}): CogCatcherState {
    return { ...cogCatcherGame.initial(1), spawnAt: 100000, ...changes };
}

/**
 * Plays the greedy bot for a number of ticks on a host.
 *
 * @param seed - The game's seed.
 * @param ticks - How many ticks to play.
 */
function playBot(seed: number, ticks: number) {
    const host = new GameHost(cogCatcherGame, seed);
    for (let step = 0; step < ticks; step++) {
        const action = greedyAction(cogCatcherGame.observe(host.state, 0), cogCatcherGame.legalActions(host.state, 0));
        if (action !== undefined) {
            expect(host.dispatch(action, step).ok).toBe(true);
        }
        expect(host.tick().ok).toBe(true);
        if (cogCatcherGame.terminal(host.state)) {
            host.dispatch({ type: "restart" }, step);
        }
    }
    return host;
}

describe("Cog Catcher start", () => {
    it("starts with the catcher in the middle, three lives and a spawn due", () => {
        const state = cogCatcherGame.initial(1);
        expect(state.catcherLane).toBe(2);
        expect(state.lives).toBe(3);
        expect(state.phase).toBe("playing");
        expect(state.cogs).toHaveLength(0);
        expect(state.spawnAt >= 24 && state.spawnAt < 40).toBe(true);
    });

    it("hides the generator and the spawn time from observers", () => {
        const observed = cogCatcherGame.observe(cogCatcherGame.initial(1), 0) as unknown as Record<string, unknown>;
        expect(observed.rng).toBe(undefined);
        expect(observed.spawnAt).toBe(undefined);
        expect(observed.score).toBe(0);
    });
});

describe("Cog Catcher falling", () => {
    it("speeds up with the score and caps at 30", () => {
        expect(fallPerTick(0)).toBe(12);
        expect(fallPerTick(4)).toBe(12);
        expect(fallPerTick(5)).toBe(14);
        expect(fallPerTick(45)).toBe(30);
        expect(fallPerTick(500)).toBe(30);
    });

    it("moves each cog down by the fall speed", () => {
        const state = quietState({ cogs: [{ id: 1, lane: 0, y: 100 }] });
        applyTo(state, { type: "tick" });
        expect(state.cogs[0]?.y).toBe(112);
        expect(state.tick).toBe(1);
    });
});

describe("Cog Catcher settling", () => {
    it("catches a cog in the catcher's lane at exactly 1000", () => {
        const state = quietState({ cogs: [{ id: 7, lane: 2, y: 988 }] });
        const events = applyTo(state, { type: "tick" });
        expect(events).toEqual([{ type: "cogCaught", id: 7, lane: 2, score: 1 }]);
        expect(state.cogs).toHaveLength(0);
        expect(state.score).toBe(1);
    });

    it("leaves a cog one short of the line falling", () => {
        const state = quietState({ cogs: [{ id: 7, lane: 2, y: 987 }] });
        expect(applyTo(state, { type: "tick" })).toEqual([]);
        expect(state.cogs).toHaveLength(1);
    });

    it("misses a cog in another lane and costs a life", () => {
        const state = quietState({ cogs: [{ id: 3, lane: 4, y: 1000 }] });
        const events = applyTo(state, { type: "tick" });
        expect(events).toEqual([{ type: "cogMissed", id: 3, lane: 4, lives: 2 }]);
        expect(state.lives).toBe(2);
    });

    it("settles several cogs in array order", () => {
        const state = quietState({
            cogs: [
                { id: 1, lane: 0, y: 995 },
                { id: 2, lane: 2, y: 990 },
            ],
        });
        const events = applyTo(state, { type: "tick" });
        expect(events.map((event) => event.type)).toEqual(["cogMissed", "cogCaught"]);
    });
});

describe("Cog Catcher game over", () => {
    it("ends the game on the last life, with no spawn that tick", () => {
        const state = quietState({ lives: 1, cogs: [{ id: 1, lane: 0, y: 1000 }], spawnAt: 1 });
        const events = applyTo(state, { type: "tick" });
        expect(events.map((event) => event.type)).toEqual(["cogMissed", "gameOver"]);
        expect(state.phase).toBe("over");
        expect(state.cogs).toHaveLength(0);
        expect(cogCatcherGame.terminal(state)).toBe(true);
    });

    it("ignores ticks and refuses moves when over", () => {
        const state = quietState({ phase: "over", lives: 0 });
        expect(applyTo(state, { type: "tick" })).toEqual([]);
        expect(state.tick).toBe(0);
        expect(applyTo(state, { type: "move", lanes: 1 })).toEqual([]);
        expect(applyTo(state, { type: "moveTo", lane: 0 })).toEqual([]);
        expect(state.catcherLane).toBe(2);
    });

    it("offers only restart when over, and restarts keeping the generator running", () => {
        const state = quietState({ phase: "over", lives: 0, score: 9, catcherLane: 4 });
        expect(cogCatcherGame.legalActions(state, 0)).toEqual([{ type: "restart" }]);
        const before = state.rng.current;
        expect(applyTo(state, { type: "restart" })).toEqual([{ type: "gameRestarted" }]);
        expect(state.phase).toBe("playing");
        expect(state.score).toBe(0);
        expect(state.lives).toBe(3);
        expect(state.catcherLane).toBe(2);
        expect(state.rng.current === before).toBe(false);
    });

    it("refuses a restart while playing", () => {
        const state = quietState({ score: 3 });
        expect(applyTo(state, { type: "restart" })).toEqual([]);
        expect(state.score).toBe(3);
    });
});

describe("Cog Catcher spawning", () => {
    it("spawns at the top once the spawn tick is reached and schedules the next", () => {
        const state = quietState({ spawnAt: 1 });
        const events = applyTo(state, { type: "tick" });
        expect(events).toHaveLength(1);
        expect(events[0]?.type).toBe("cogSpawned");
        expect(state.cogs[0]?.y).toBe(0);
        expect(state.nextId).toBe(2);
        expect(state.spawnAt >= 25 && state.spawnAt < 41).toBe(true);
    });

    it("does not spawn before the spawn tick", () => {
        const state = quietState({ spawnAt: 2 });
        expect(applyTo(state, { type: "tick" })).toEqual([]);
    });

    it("orders a catch before a spawn within one tick", () => {
        const state = quietState({ spawnAt: 1, cogs: [{ id: 1, lane: 2, y: 1000 }] });
        const events = applyTo(state, { type: "tick" });
        expect(events.map((event) => event.type)).toEqual(["cogCaught", "cogSpawned"]);
    });
});

describe("Cog Catcher moving", () => {
    it("moves one lane and reports it", () => {
        const state = quietState();
        expect(applyTo(state, { type: "move", lanes: -1 })).toEqual([{ type: "catcherMoved", from: 2, to: 1 }]);
        expect(state.catcherLane).toBe(1);
    });

    it("refuses a move past either edge", () => {
        const left = quietState({ catcherLane: 0 });
        expect(applyTo(left, { type: "move", lanes: -1 })).toEqual([]);
        expect(left.catcherLane).toBe(0);
        const right = quietState({ catcherLane: 4 });
        expect(applyTo(right, { type: "move", lanes: 1 })).toEqual([]);
        expect(right.catcherLane).toBe(4);
    });

    it("moves to a lane, refusing the current and off-grid lanes", () => {
        const state = quietState();
        expect(applyTo(state, { type: "moveTo", lane: 2 })).toEqual([]);
        expect(applyTo(state, { type: "moveTo", lane: 5 })).toEqual([]);
        expect(applyTo(state, { type: "moveTo", lane: -1 })).toEqual([]);
        expect(applyTo(state, { type: "moveTo", lane: 4 })).toEqual([{ type: "catcherMoved", from: 2, to: 4 }]);
    });

    it("lists only legal player actions", () => {
        const edge = cogCatcherGame.legalActions(quietState({ catcherLane: 0 }), 0);
        expect(edge.some((action) => action.type === "move" && action.lanes === -1)).toBe(false);
        expect(edge.some((action) => action.type === "tick")).toBe(false);
        expect(edge).toHaveLength(5);
    });
});

describe("Cog Catcher bot games", () => {
    it("replays a 2000-tick bot game to the same final state", () => {
        const host = playBot(1, 2000);
        const replayed = runReplay(cogCatcherGame, host.toReplay());
        expect(replayed.stopped).toBe(false);
        expect(replayed.state).toEqual(host.state);
    });

    it("scores at least 20 from seed 1", () => {
        const host = new GameHost(cogCatcherGame, 1);
        let best = 0;
        for (let step = 0; step < 2000; step++) {
            const action = greedyAction(cogCatcherGame.observe(host.state, 0), cogCatcherGame.legalActions(host.state, 0));
            if (action !== undefined) {
                host.dispatch(action, step);
            }
            host.tick();
            best = Math.max(best, host.state.score);
            if (cogCatcherGame.terminal(host.state)) {
                break;
            }
        }
        expect(best >= 20).toBe(true);
    });
});
