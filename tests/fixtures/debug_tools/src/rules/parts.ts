// A real-time fixture game for debug tools: a box of parts that are picked out of it.

import { defineGame } from "@cogs/engine/rules";

interface PartsState {
    ticks: number;
    parts: string[];
}

type PartsAction = { type: "tick" } | { type: "pick"; part: string };

const partsGame = defineGame({
    stateVersion: 1,
    tickRate: 30,
    initial(): PartsState {
        return { ticks: 0, parts: ["axle", "bolt", "bracket"] };
    },
    apply(state: PartsState, action: PartsAction): never[] {
        switch (action.type) {
            case "tick":
                state.ticks++;
                return [];
            case "pick":
                if (!state.parts.includes(action.part)) {
                    throw new Error("there is no such part");
                }
                state.parts = state.parts.filter((part) => part !== action.part);
                return [];
        }
    },
    observe(state: PartsState): PartsState {
        return state;
    },
    legalActions(state: PartsState): PartsAction[] {
        return state.parts.map((part) => ({ type: "pick", part }));
    },
    terminal(): boolean {
        return false;
    },
});

export { partsGame };
export type { PartsAction, PartsState };
