// The rules of the game that crashes: a count of what was added, and of the ticks.

import { defineGame } from "@cogs/engine/rules";

interface CounterState {
    count: number;
    ticks: number;
}
type CounterAction = { type: "add" };

const counterGame = defineGame({
    stateVersion: 1,
    tickRate: 60,
    initial: (): CounterState => ({ count: 0, ticks: 0 }),
    apply: (state: CounterState, action: CounterAction | { type: "tick" }): never[] => {
        if (action.type === "tick") {
            state.ticks++;
        } else {
            state.count++;
        }
        return [];
    },
    observe: (state: CounterState) => state,
    legalActions: (): CounterAction[] => [{ type: "add" }],
    terminal: () => false,
});

export { counterGame };
export type { CounterAction, CounterState };
