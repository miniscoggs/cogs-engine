// The rules: what the game's state is and how each action changes it. Nothing here draws or reads
// input, so a test can play the whole game without a window.

import { defineGame } from "@cogs/engine/rules";

interface TapState {
    taps: number;
}

type TapAction = { type: "tap" };

/** What an action made happen, for the view to react to. */
type TapEvent = { type: "tapped"; taps: number };

const tapGame = defineGame({
    stateVersion: 1, // add one when the shape of the state changes
    initial: (): TapState => ({ taps: 0 }),
    apply(state: TapState, action: TapAction): TapEvent[] {
        switch (action.type) {
            case "tap":
                state.taps++;
                return [{ type: "tapped", taps: state.taps }];
        }
    },
    observe: (state: TapState): TapState => state, // what a player may see: here, everything
    legalActions: (): TapAction[] => [{ type: "tap" }],
    terminal: () => false, // whether the game is over
});

export { tapGame };
export type { TapAction, TapEvent, TapState };
