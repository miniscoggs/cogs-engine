// The app's own state, above the game's rules: which screen shows and whether the pause menu is
// open. The scene controller reads it; the input handlers and the menus change it.

import { defineApp } from "@cogs/engine";

type DemoScreen = "splash" | "menu" | "settings" | "controls" | "game";

/** Which screens the player is on. */
interface DemoScreens {
    screen: DemoScreen;
    /** The pause menu, or the settings reached from it, over the game. */
    menuOpen: boolean;
}

type DemoScreensAction = {
    type: "leaveSplash" | "play" | "openSettings" | "openControls" | "back" | "openMenu" | "closeMenu" | "quitToMenu" | "recover";
};

/**
 * Goes one screen back: controls to settings, settings to where it was opened from, and the pause
 * menu to the game. Nothing elsewhere.
 *
 * @param state - The screens, changed in place.
 */
function goBack(state: DemoScreens): void {
    if (state.screen === "controls") {
        state.screen = "settings";
    } else if (state.screen === "settings") {
        state.screen = state.menuOpen ? "game" : "menu";
    } else if (state.screen === "game") {
        state.menuOpen = false;
    }
}

/**
 * Makes one move between screens; a move the screen does not offer changes nothing.
 *
 * @param state - The screens, changed in place.
 * @param action - The move.
 */
function applyScreens(state: DemoScreens, action: DemoScreensAction): void {
    const paused = state.screen === "game" && state.menuOpen;
    switch (action.type) {
        case "leaveSplash":
            if (state.screen === "splash") {
                state.screen = "menu";
            }
            break;
        case "play":
            if (state.screen === "menu") {
                state.screen = "game";
                state.menuOpen = false;
            }
            break;
        case "openSettings":
            if (state.screen === "menu" || paused) {
                state.screen = "settings";
            }
            break;
        case "openControls":
            if (state.screen === "settings") {
                state.screen = "controls";
            }
            break;
        case "back":
            goBack(state);
            break;
        case "openMenu":
            if (state.screen === "game") {
                state.menuOpen = true;
            }
            break;
        case "closeMenu":
            if (paused) {
                state.menuOpen = false;
            }
            break;
        case "quitToMenu":
            if (paused) {
                state.screen = "menu";
                state.menuOpen = false;
            }
            break;
        case "recover": // from errors, wherever they were
            state.screen = "menu";
            state.menuOpen = false;
            break;
    }
}

/** Makes the store, on the splash. */
function createScreens() {
    return defineApp({ initial: (): DemoScreens => ({ screen: "splash", menuOpen: false }), apply: applyScreens });
}

const screens = createScreens();

export { createScreens, screens };
export type { DemoScreen, DemoScreens, DemoScreensAction };
