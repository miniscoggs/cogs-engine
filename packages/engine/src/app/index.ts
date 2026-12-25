// The app: starting a game in the engine, and the services it reaches while it runs.

export { AppStore, defineApp } from "./store";
export type { AppDefinition } from "./store";
export { input, useControlsSelection, useInputLabel } from "./input";
export type { InputCaptureDone, InputDevice } from "./input";
export { replayFile } from "./replay_file";
export type { ReplayFileOptions } from "./replay_file";
export { assets, audio, clock, platform } from "./services";
export type {
    AssetScopeHandle,
    AssetsProgress,
    FontHandle,
    NodeHandle,
    PlatformFeature,
    SoundHandle,
    TextureHandle,
    TweenHandle,
    VoiceHandle,
} from "./services";
export { defineSettings, Settings } from "./settings";
export type { SettingsDefinition, SettingsEngineValues, SettingsValue, SettingsValues } from "./settings";
export { AppGame, startGame } from "./start";
export type { AppConfig, AppFrame, AppInputEvent } from "./start";
