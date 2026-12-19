// The scene controller: the scene stack the app's screens call for.

import type { DemoScreens } from "../control";

/**
 * Returns the scene ids wanted now, from the bottom of the stack up.
 *
 * @param screens - The app's screen state.
 */
function sceneStack(screens: DemoScreens): string[] {
    if (screens.screen === "splash") {
        return ["splash"];
    }
    return screens.menuOpen ? ["gameplay", "pause"] : ["gameplay"];
}

export default sceneStack;
