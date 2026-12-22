// Control: the app's screen state and the input handlers that change it and dispatch actions.

export { default as controls } from "./controls";
export { gameplayInput, pauseInput, splashInput } from "./input";
export { leaveSplash, screens, setMenuOpen, startScreens } from "./screens";
export type { DemoScreens } from "./screens";
