// The app: starting a game in the engine, and the services it reaches while it runs.

export { AppStore, defineApp } from "./store";
export type { AppDefinition } from "./store";
export { input } from "./input";
export type { InputCaptureDone, InputDevice } from "./input";
export { assets, audio, clock } from "./services";
export type {
    AssetScopeHandle,
    AssetsProgress,
    FontHandle,
    NodeHandle,
    SoundHandle,
    TextureHandle,
    TweenHandle,
    VoiceHandle,
} from "./services";
export { AppGame, startGame } from "./start";
export type { AppConfig, AppFrame, AppInputEvent } from "./start";
