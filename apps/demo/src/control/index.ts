// Control: the app's screens, what the player keeps between runs, and the input handlers that change
// the screens and dispatch actions.

export { screens } from "./app";
export type { DemoScreens } from "./app";
export { default as controls } from "./controls";
export type { DemoAction } from "./controls";
export { actionLabels, CANCEL_BINDINGS, captureBinding, resetDevice, stepPreset } from "./rebinding";
export { gameOverInput, gameplayInput, pauseInput } from "./input";
export { onQuit, quitGame } from "./quit";
export { bestScore, loadRecords, recordScore } from "./records";
export { default as settings } from "./settings";
