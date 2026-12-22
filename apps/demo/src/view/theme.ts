// The demo's look: the engine's default theme with a larger title, and the sizes its screens use.

import { defineTheme } from "@cogs/engine/widgets/theme";

const theme = defineTheme({ text: { title: 48 } });

/** Sizes in dp. */
const sizes = {
    menu: 360,
    logo: 160,
    emblem: 64,
    life: 24,
    pauseButton: 56,
};

const DIMMED_LIFE = 0.2;
const PRESSED_OPACITY = 0.6;

export { DIMMED_LIFE, PRESSED_OPACITY, sizes, theme };
