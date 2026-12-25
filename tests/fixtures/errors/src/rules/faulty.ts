// The rules of the game that goes wrong on request: refuse makes them throw.

import { defineGame } from "@cogs/engine/rules";

interface FaultyState {
    count: number;
    /** Makes every render of the view throw. */
    poisoned: boolean;
}
type FaultyAction = { type: "add" | "poison" } | { type: "refuse"; parts: string[] };

const faultyGame = defineGame({
    stateVersion: 1,
    initial: (): FaultyState => ({ count: 0, poisoned: false }),
    apply: (state: FaultyState, action: FaultyAction): never[] => {
        state.count++;
        if (action.type === "refuse") {
            throw new Error("the rules failed on purpose");
        }
        state.poisoned ||= action.type === "poison";
        return [];
    },
    observe: (state: FaultyState) => state,
    legalActions: (): FaultyAction[] => [{ type: "add" }],
    terminal: () => false,
});

export { faultyGame };
export type { FaultyAction, FaultyState };
