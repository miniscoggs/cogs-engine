// The scene controller: the scene stack the app's screens call for.

import type { DemoScreens } from "../control/app";

/**
 * Returns the scene ids wanted now, from the bottom of the stack up.
 *
 * @param screens - The app's screen state.
 * @param over - Whether the game has ended.
 */
function sceneStack(screens: DemoScreens, over: boolean): string[] {
    const { screen, menuOpen } = screens;
    if (screen === "game") {
        if (menuOpen) {
            return ["gameplay", "pause"];
        }
        return over ? ["gameplay", "gameover"] : ["gameplay"];
    }
    // settings reached from the pause menu keep the game under them
    return menuOpen ? ["gameplay", screen] : [screen];
}

export default sceneStack;
