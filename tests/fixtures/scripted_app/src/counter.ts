// A real-time fixture game for the scripted app: it counts ticks and "bump" actions.

import { defineGame } from "@cogs/engine/rules";

interface CounterState {
    ticks: number;
    bumps: number;
}

type CounterAction = { type: "tick" } | { type: "bump" } | { type: "refuse" };

type CounterEvent = { type: "bumped"; bumps: number };

const counterGame = defineGame({
    stateVersion: 1,
    tickRate: 30,
    initial(): CounterState {
        return { ticks: 0, bumps: 0 };
    },
    apply(state: CounterState, action: CounterAction): CounterEvent[] {
        switch (action.type) {
            case "tick":
                state.ticks++;
                return [];
            case "bump":
                state.bumps++;
                return [{ type: "bumped", bumps: state.bumps }];
            case "refuse":
                throw new Error("refused on purpose");
        }
    },
    observe(state: CounterState): CounterState {
        return state;
    },
    legalActions(): CounterAction[] {
        return [{ type: "bump" }];
    },
    terminal(): boolean {
        return false;
    },
});

export { counterGame };
export type { CounterAction, CounterEvent, CounterState };
