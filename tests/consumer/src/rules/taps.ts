// The rules: count taps.

import { defineGame } from "@cogs/engine/rules";

interface TapState {
    taps: number;
}

type TapAction = { type: "tap" };

const tapGame = defineGame({
    stateVersion: 1,
    initial(): TapState {
        return { taps: 0 };
    },
    apply(state: TapState, action: TapAction): { type: "tapped"; taps: number }[] {
        switch (action.type) {
            case "tap":
                state.taps++;
                return [{ type: "tapped", taps: state.taps }];
        }
    },
    observe(state: TapState): TapState {
        return state;
    },
    legalActions(): TapAction[] {
        return [{ type: "tap" }];
    },
    terminal(): boolean {
        return false;
    },
});

export { tapGame };
