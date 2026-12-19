// The app: starting a game in the engine, and the services it reaches while it runs.

export { assets, audio, clock, input } from "./services";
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
