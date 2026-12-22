// The demo's actions, keys and controller buttons, beside the engine's confirm and pointer actions.

import { defineControls } from "@cogs/engine";

const controls = defineControls({
    contexts: {
        play: ["left", "right"],
        // apart from play, as it works in the game and in the menus over it
        pausing: ["pause"],
    },
    presets: {
        keyboard: [{ id: "standard", bindings: { left: ["Left", "A"], right: ["Right", "D"], pause: ["P", "Escape"] } }],
        controller: [
            {
                id: "standard",
                bindings: { left: ["pad:dpad_left", "axis:left_x-"], right: ["pad:dpad_right", "axis:left_x+"], pause: ["pad:start"] },
            },
        ],
    },
});

export default controls;
