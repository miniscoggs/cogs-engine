// Scenes: the parts of a game's view, stacked and swapped by the scene director to follow the
// controller's answer.

export { SceneContext, SceneTask } from "./context";
export type { SceneTaskBody, SceneWait } from "./context";
export { SceneDirector } from "./director";
export type { SceneDirectorOptions } from "./director";
export { definePrefab, defineScene } from "./scene";
export type {
    Prefab,
    PrefabResult,
    Scene,
    SceneAssetHandles,
    SceneAssetSpec,
    SceneAssetSpecs,
    SceneDefinition,
    SceneEventHandlers,
    SceneEventType,
    SceneTransition,
} from "./scene";
