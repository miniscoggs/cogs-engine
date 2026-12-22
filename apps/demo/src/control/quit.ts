// Quitting, which only the running app can do and the main menu asks for.

let quitter: ((this: void) => void) | undefined;

/**
 * Sets how to quit.
 *
 * @param quit - Quits the app.
 */
function onQuit(quit: (this: void) => void): void {
    quitter = quit;
}

/** Quits the app. */
function quitGame(): void {
    quitter?.();
}

export { onQuit, quitGame };
