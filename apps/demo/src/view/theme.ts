// The demo's look: the engine's default theme with a larger title, and the sizes its screens use.

import { defineTheme } from "@cogs/engine/widgets/theme";

const theme = defineTheme({ text: { title: 48 } });

/** Sizes in dp. */
const sizes = {
    menu: 360,
    controls: 720,
    settingName: 88,
    percent: 48,
    actionName: 104,
    logo: 160,
    emblem: 64,
    life: 24,
    pauseButton: 56,
};

/** The window width, in dp, from which the settings and controls lay out in one line what is stacked on a phone. */
const WIDE = 760;

const DIMMED_LIFE = 0.2;
const PRESSED_OPACITY = 0.6;

export { DIMMED_LIFE, PRESSED_OPACITY, sizes, theme, WIDE };
