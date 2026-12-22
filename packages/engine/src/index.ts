// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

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
export { AppGame, assets, audio, clock, input, startGame } from "./app";
export type {
    AppConfig,
    AppFrame,
    AppInputEvent,
    AssetScopeHandle,
    AssetsProgress,
    FontHandle,
    NodeHandle,
    SoundHandle,
    TextureHandle,
    TweenHandle,
    VoiceHandle,
} from "./app";
export { createNode, createSprite, createText, setCamera, setUiScale, viewMetrics, ViewNode, ViewTween, wait } from "./view";
export type {
    ViewBoxStyle,
    ViewColor,
    ViewEasing,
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
    serialisePlain,
    serialiseReplay,
} from "./game";
export type {
    GameFailure,
    GameHostOptions,
    GameHostSaved,
    GameLoggedAction,
    GameReplay,
    GameReplayOptions,
    GameReplayResult,
    GameStampedEvent,
    GameStepResult,
} from "./game";
