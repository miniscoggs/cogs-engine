// The demo's actions and keys, beside the engine's confirm and pointer actions.

import { defineControls } from "@cogs/engine";

const controls = defineControls({
    contexts: {
        play: ["left", "right"],
        // apart from play, as it works in the game and in the pause menu
        pausing: ["pause"],
    },
    presets: {
        keyboard: [{ id: "standard", bindings: { left: ["Left", "A"], right: ["Right", "D"], pause: ["P", "Escape"] } }],
    },
});

export default controls;
