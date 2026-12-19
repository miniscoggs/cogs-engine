// Cog Catcher's rules: cogs fall down five lanes and the player slides a catcher along the bottom.

import { createRng, defineGame, nextInt } from "@cogs/engine/rules";
import type { RulesRng } from "@cogs/engine/rules";

const LANES = 5;
const CATCH_LINE = 1000; // a cog's y when it reaches the catcher
const START_LIVES = 3;
const BASE_FALL = 12;
const MAX_FALL = 30;
const SCORE_PER_SPEED_STEP = 5;
const FALL_PER_STEP = 2;
const MIN_SPAWN_GAP = 24;
const SPAWN_GAP_SPREAD = 16;

interface CogCatcherCog {
    id: number;
    lane: number;
    y: number;
}

interface CogCatcherState {
    tick: number;
    rng: RulesRng;
    phase: "playing" | "over";
    catcherLane: number;
    cogs: CogCatcherCog[];
    nextId: number;
    score: number;
    lives: number;
    spawnAt: number;
}

/** What a player sees: the state without the generator and the next spawn time. */
type CogCatcherObservation = Omit<CogCatcherState, "rng" | "spawnAt">;

type CogCatcherAction =
    | { type: "tick" }
    | { type: "move"; lanes: -1 | 1 }
    | { type: "moveTo"; lane: number }
    | { type: "restart" };

type CogCatcherEvent =
    | { type: "cogSpawned"; id: number; lane: number }
    | { type: "cogCaught"; id: number; lane: number; score: number }
    | { type: "cogMissed"; id: number; lane: number; lives: number }
    | { type: "catcherMoved"; from: number; to: number }
    | { type: "gameOver"; score: number }
    | { type: "gameRestarted" };

/**
 * Builds a game's starting state around a generator, drawing the first spawn time from it.
 *
 * @param rng - The generator to keep in the state.
 */
function freshState(rng: RulesRng): CogCatcherState {
    return {
        tick: 0,
        rng,
        phase: "playing",
        catcherLane: Math.floor(LANES / 2),
        cogs: [],
        nextId: 1,
        score: 0,
        lives: START_LIVES,
        spawnAt: MIN_SPAWN_GAP + nextInt(rng, SPAWN_GAP_SPREAD),
    };
}

/**
 * Returns how far each cog falls this tick: faster as the score climbs, up to a cap.
 *
 * @param score - The current score.
 */
function fallPerTick(score: number): number {
    return Math.min(MAX_FALL, BASE_FALL + Math.floor(score / SCORE_PER_SPEED_STEP) * FALL_PER_STEP);
}

/**
 * Runs one fixed step: fall, settle, game over, spawn, in that order.
 *
 * @param state - The state, changed in place.
 */
function runTick(state: CogCatcherState): CogCatcherEvent[] {
    const events: CogCatcherEvent[] = [];
    state.tick++;
    const fall = fallPerTick(state.score);
    const falling: CogCatcherCog[] = [];
    for (const cog of state.cogs) {
        cog.y += fall;
        if (cog.y < CATCH_LINE) {
            falling.push(cog);
        } else if (cog.lane === state.catcherLane) {
            state.score++;
            events.push({ type: "cogCaught", id: cog.id, lane: cog.lane, score: state.score });
        } else {
            state.lives--;
            events.push({ type: "cogMissed", id: cog.id, lane: cog.lane, lives: state.lives });
        }
    }
    state.cogs = falling;
    if (state.lives <= 0) {
        state.phase = "over";
        events.push({ type: "gameOver", score: state.score });
        return events;
    }
    if (state.tick >= state.spawnAt) {
        const lane = nextInt(state.rng, LANES);
        const id = state.nextId++;
        state.cogs.push({ id, lane, y: 0 });
        state.spawnAt = state.tick + MIN_SPAWN_GAP + nextInt(state.rng, SPAWN_GAP_SPREAD);
        events.push({ type: "cogSpawned", id, lane });
    }
    return events;
}

/**
 * Moves the catcher to a lane; an off-grid or unchanged lane changes nothing.
 *
 * @param state - The state, changed in place.
 * @param lane - The lane to move to.
 */
function moveCatcher(state: CogCatcherState, lane: number): CogCatcherEvent[] {
    if (state.phase !== "playing" || lane < 0 || lane >= LANES || lane === state.catcherLane) {
        return [];
    }
    const from = state.catcherLane;
    state.catcherLane = lane;
    return [{ type: "catcherMoved", from, to: lane }];
}

/**
 * Starts a new round after a game over, leaving the generator where it was.
 *
 * @param state - The state, changed in place.
 */
function restart(state: CogCatcherState): CogCatcherEvent[] {
    if (state.phase !== "over") {
        return [];
    }
    Object.assign(state, freshState(state.rng));
    return [{ type: "gameRestarted" }];
}

const cogCatcherGame = defineGame({
    stateVersion: 1,
    tickRate: 30,
    initial: (seed: number): CogCatcherState => freshState(createRng(seed)),
    apply(state: CogCatcherState, action: CogCatcherAction): CogCatcherEvent[] {
        switch (action.type) {
            case "tick":
                return state.phase === "playing" ? runTick(state) : [];
            case "move":
                return moveCatcher(state, state.catcherLane + action.lanes);
            case "moveTo":
                return moveCatcher(state, action.lane);
            case "restart":
                return restart(state);
        }
    },
    observe: (state: CogCatcherState): CogCatcherObservation => ({
        tick: state.tick,
        phase: state.phase,
        catcherLane: state.catcherLane,
        cogs: state.cogs,
        nextId: state.nextId,
        score: state.score,
        lives: state.lives,
    }),
    legalActions(state: CogCatcherState): CogCatcherAction[] {
        if (state.phase === "over") {
            return [{ type: "restart" }];
        }
        const actions: CogCatcherAction[] = [];
        if (state.catcherLane > 0) {
            actions.push({ type: "move", lanes: -1 });
        }
        if (state.catcherLane < LANES - 1) {
            actions.push({ type: "move", lanes: 1 });
        }
        for (let lane = 0; lane < LANES; lane++) {
            if (lane !== state.catcherLane) {
                actions.push({ type: "moveTo", lane });
            }
        }
        return actions;
    },
    terminal: (state: CogCatcherState) => state.phase === "over",
});

export { cogCatcherGame, fallPerTick, LANES };
export type { CogCatcherAction, CogCatcherCog, CogCatcherEvent, CogCatcherObservation, CogCatcherState };
