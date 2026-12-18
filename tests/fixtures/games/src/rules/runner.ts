// A real-time fixture game: a runner moves each tick and picks up seeded coins. "stumble" and an
// armed trap change the state and then throw, so the host has something to roll back.

import { createRng, defineGame, nextFloat, nextInt } from "@cogs/engine/rules";
import type { RulesRng } from "@cogs/engine/rules";

interface RunnerState {
    rng: RulesRng;
    position: number;
    speed: number;
    coins: number;
    nextCoin: number;
    wobble: number;
    trapArmed: boolean;
}

type RunnerAction =
    | { type: "tick" }
    | { type: "boost"; amount: number }
    | { type: "stumble" }
    | { type: "arm" };

type RunnerEvent = { type: "coin"; total: number } | { type: "boosted"; speed: number };

const runnerGame = defineGame({
    stateVersion: 3,
    tickRate: 10,
    initial(seed: number): RunnerState {
        const rng = createRng(seed);
        const nextCoin = 2 + nextInt(rng, 5);
        return { rng, position: 0, speed: 1, coins: 0, nextCoin, wobble: 0, trapArmed: false };
    },
    apply(state: RunnerState, action: RunnerAction): RunnerEvent[] {
        switch (action.type) {
            case "tick": {
                state.position += state.speed;
                state.wobble = nextFloat(state.rng); // a float in the state, kept exactly
                if (state.trapArmed) {
                    throw new Error("sprang the trap");
                }
                if (state.position < state.nextCoin) {
                    return [];
                }
                state.coins++;
                state.nextCoin = state.position + 2 + nextInt(state.rng, 5);
                return [{ type: "coin", total: state.coins }];
            }
            case "boost":
                if (action.amount < 1) {
                    throw new Error("a boost needs a positive amount");
                }
                state.speed += action.amount;
                return [{ type: "boosted", speed: state.speed }];
            case "stumble":
                state.speed = 0;
                state.position = -1;
                throw new Error("stumbled");
            case "arm":
                state.trapArmed = true;
                return [];
        }
    },
    observe: (state: RunnerState) => state,
        legalActions(state: RunnerState, player: number): RunnerAction[] {
        return player === 0 && state.speed < 5 ? [{ type: "boost", amount: 1 }] : [];
    },
    terminal: (state: RunnerState) => state.coins >= 10,
    onStateVersionChange: "replay",
});

export { runnerGame };
export type { RunnerAction, RunnerEvent, RunnerState };
