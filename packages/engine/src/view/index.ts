// The view: nodes in the engine's view tree, tweens on them, and the window they draw in.

export { setUiScale, viewMetrics } from "./metrics";
export type { ViewMetrics } from "./metrics";
export { createNode, createSprite, createText, setCamera, ViewNode } from "./node";
export type {
    ViewBoxStyle,
    ViewLayoutStyle,
    ViewNodeOptions,
    ViewParent,
    ViewSpriteOptions,
    ViewSpriteStyle,
    ViewTextOptions,
    ViewTextStyle,
    ViewVec2,
} from "./node";
export { ViewTween, wait } from "./tween";
export type { ViewColor, ViewEasing, ViewTweenOptions, ViewTweenTarget } from "./tween";
