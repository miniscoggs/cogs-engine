// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../native.d.ts" />
// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- the same
/// <reference path="./native.d.ts" />

// @cogs/engine/ui: the component layer.

export { useDraggable, useFocusable, usePressable } from "./behaviours";
export type {
    UiDraggable,
    UiDraggableOptions,
    UiDragOffset,
    UiFocusable,
    UiFocusableOptions,
    UiPressable,
    UiPressableOptions,
} from "./behaviours";
export type { UiEvent, UiEventHandler, UiEventProps, UiNavEvent, UiPointerEvent } from "./events";
export { createContext, useContext, useEffect, useMemo, useReducer, useRef, useState } from "./hooks";
export type { UiContext, UiDependencies, UiEffectCleanup, UiRef, UiSetState } from "./hooks";

export { Fragment, h } from "./jsx";
export type {
    UiBoxProps,
    UiChild,
    UiComponent,
    UiElement,
    UiElementProps,
    UiImageProps,
    UiKey,
    UiNode,
    UiTextProps,
} from "./jsx";
export { mountUi } from "./root";
export type { UiRoot } from "./root";
export { useAppState, useGameState } from "./stores";
