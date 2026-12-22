// The demo's actions, keys and controller buttons, beside the engine's confirm and pointer actions.

import { defineControls } from "@cogs/engine";

const controls = defineControls({
    // one context, though the menus over the game only take pause: a rebind swaps within a context,
    // so one key never ends up both moving and pausing
    contexts: { play: ["left", "right", "pause"] },
    presets: {
        keyboard: [
            { id: "arrows", bindings: { left: ["Left"], right: ["Right"], pause: ["P", "Escape"] } },
            { id: "wasd", bindings: { left: ["A"], right: ["D"], pause: ["P", "Escape"] } },
        ],
        controller: [
            {
                id: "stick",
                bindings: { left: ["pad:dpad_left", "axis:left_x-"], right: ["pad:dpad_right", "axis:left_x+"], pause: ["pad:start"] },
            },
            { id: "shoulders", bindings: { left: ["pad:left_shoulder"], right: ["pad:right_shoulder"], pause: ["pad:start"] } },
        ],
    },
});

type DemoAction = "left" | "right" | "pause";

export default controls;
export type { DemoAction };
