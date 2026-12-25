// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />
// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- the same
/// <reference path="./ui/native.d.ts" />

/**
 * Writes one line to the engine's log, the same place as Lua's print.
 *
 * @param message - The text to log.
 *
 * @example
 * ```ts
 * import { log } from "@cogs/engine";
 *
 * log("level loaded");
 * ```
 */
function log(message: string): void {
    cogs_native.log(message);
}

export { log };
export {
    AppGame,
    AppStore,
    assets,
    audio,
    clock,
    defineApp,
    defineSettings,
    input,
    platform,
    replayFile,
    Settings,
    startGame,
    useControlsSelection,
    useInputLabel,
} from "./app";
export type {
    AppConfig,
    AppDefinition,
    AppFrame,
    AppInputEvent,
    AssetScopeHandle,
    AssetsProgress,
    FontHandle,
    InputCaptureDone,
    InputDevice,
    NodeHandle,
    PlatformFeature,
    ReplayFileOptions,
    SettingsDefinition,
    SettingsEngineValues,
    SettingsValue,
    SettingsValues,
    SoundHandle,
    TextureHandle,
    TweenHandle,
    VoiceHandle,
} from "./app";
export {
    controlsAreCustom,
    controlsBindings,
    defaultControls,
    defineControls,
    rebindControls,
    resetControls,
    resolveControls,
} from "./controls";
export type {
    Controls,
    ControlsBindings,
    ControlsContext,
    ControlsDefinition,
    ControlsDevice,
    ControlsDeviceSelection,
    ControlsPreset,
    ControlsResolvedBinding,
    ControlsSelection,
} from "./controls";
export { definePersisted, defineProgress, PersistedFile } from "./storage";
export type { PersistedDefinition, PersistedLoad, PersistedOutcome, ProgressDefinition, ProgressFile } from "./storage";
export { createNode, createSprite, createText, setCamera, setUiScale, viewMetrics, ViewNode, ViewTween, wait } from "./view";
export type {
    ViewBoxStyle,
    ViewColor,
    ViewEasing,
    ViewLayoutStyle,
    ViewMetrics,
    ViewNodeOptions,
    ViewParent,
    ViewSpriteOptions,
    ViewSpriteStyle,
    ViewTextOptions,
    ViewTextStyle,
    ViewTweenOptions,
    ViewTweenTarget,
    ViewVec2,
} from "./view";
export { definePrefab, defineScene, SceneContext, SceneDirector, SceneTask } from "./scenes";
export type {
    Prefab,
    PrefabResult,
    Scene,
    SceneAssetHandles,
    SceneAssetSpec,
    SceneDefinition,
    SceneTaskBody,
    SceneTransition,
    SceneWait,
} from "./scenes";
export {
    checkPlain,
    clonePlain,
    GameHost,
    parsePlain,
    parseReplay,
    replayStateText,
    runReplay,
    savedAt,
    serialisePlain,
    serialiseReplay,
} from "./game";
export type {
    GameFailure,
    GameHostListener,
    GameHostOptions,
    GameHostSaved,
    GameLoggedAction,
    GameReplay,
    GameReplayOptions,
    GameReplayResult,
    GameSnapshot,
    GameStampedEvent,
    GameStepResult,
} from "./game";
