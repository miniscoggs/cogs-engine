// The controls: which keys and buttons press "tap", and what a press does.

import { defineControls } from "@cogs/engine";
import type { AppInputEvent } from "@cogs/engine";

import type { TapAction } from "../rules/taps";

const controls = defineControls({
    contexts: { play: ["tap"] }, // a scene names the contexts whose actions work in it
    presets: {
        keyboard: [{ id: "standard", bindings: { tap: ["Space", "mouse:left", "touch"] } }],
        controller: [{ id: "standard", bindings: { tap: ["pad:south"] } }],
    },
});

/**
 * Turns a press of "tap" into the rules' action.
 *
 * @param event - What the player did.
 * @param dispatch - Gives an action to the rules.
 */
function playInput(event: AppInputEvent, dispatch: (this: void, action: TapAction) => boolean): void {
    if (event.type === "actionPressed" && event.action === "tap") {
        dispatch({ type: "tap" });
    }
}

export { controls, playInput };
