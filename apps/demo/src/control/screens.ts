// The app's own state, above the game's rules: which screen shows and whether the pause menu is
// open. The scene controller reads it; the input handlers change it.

/** Which screens the player is on. */
interface DemoScreens {
    screen: "splash" | "game";
    menuOpen: boolean;
}

const screens: DemoScreens = { screen: "splash", menuOpen: false };

/**
 * Sets where the app starts: on the splash for a new game, or straight in when a hot reload
 * carried a game already under way.
 *
 * @param gameUnderWay - Whether the game has run any ticks.
 */
function startScreens(gameUnderWay: boolean): void {
    screens.screen = gameUnderWay ? "game" : "splash";
    screens.menuOpen = false;
}

/** Leaves the splash for the game; nothing once there. */
function leaveSplash(): void {
    screens.screen = "game";
}

/**
 * Opens or closes the pause menu.
 *
 * @param open - Whether it should be open.
 */
function setMenuOpen(open: boolean): void {
    screens.menuOpen = open;
}

export { leaveSplash, screens, setMenuOpen, startScreens };
export type { DemoScreens };
