// Control: the app's screens, what the player keeps between runs, and the input handlers that change
// the screens and dispatch actions.

export { screens } from "./app";
export type { DemoScreens } from "./app";
export { default as controls } from "./controls";
export { gameOverInput, gameplayInput, pauseInput } from "./input";
export { onQuit, quitGame } from "./quit";
export { bestScore, loadRecords, recordScore } from "./records";
