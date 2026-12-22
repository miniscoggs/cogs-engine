// Behaviours: hooks that give an element's handlers and the passing state a widget draws, eg
// whether it is pressed. Spread the props on one host element; those of several do not clash.

import type { UiEvent, UiEventProps, UiPointerEvent } from "./events";
import { useRef, useState, useStore } from "./hooks";
import type { UiSharedProps } from "./jsx";
import { checkStore } from "./root";
import type { UiStore } from "./stores";

interface UiPressableOptions {
    /** A pointer clicked it, or it was confirmed while focused. */
    onClick?: (this: void, event: UiEvent) => void;
    /** Takes presses but does nothing with them. Default false. */
    disabled?: boolean;
}

interface UiPressable {
    /** Whether the mouse is over it. */
    hovered: boolean;
    /** Whether a pointer holds it, even one that has since moved off. */
    pressed: boolean;
    props: Pick<UiSharedProps, "interactive" | "onPress" | "onRelease" | "onClick" | "onEnter" | "onLeave">;
}

interface UiFocusableOptions {
    /** Takes the focus when its scope opens. Default false. */
    autoFocus?: boolean;
    /** Cannot be focused. Default false. */
    disabled?: boolean;
}

interface UiFocusable {
    focused: boolean;
    /** Whether to show that it is focused: the player last used keys or a controller. */
    focusVisible: boolean;
    props: Pick<UiSharedProps, "focusable" | "autoFocus" | "onFocus" | "onBlur">;
}

/** How far a drag has gone since it started, in dp. */
interface UiDragOffset {
    x: number;
    y: number;
}

interface UiDraggableOptions {
    onDragStart?: (this: void, event: UiPointerEvent) => void;
    onDrag?: (this: void, event: UiPointerEvent, offset: UiDragOffset) => void;
    /** Let go, wherever that is. */
    onDragEnd?: (this: void, event: UiPointerEvent, offset: UiDragOffset) => void;
    /** Takes drags but does nothing with them. Default false. */
    disabled?: boolean;
}

interface UiDraggable {
    dragging: boolean;
    props: Pick<UiSharedProps, "interactive" | "onDragStart" | "onDrag" | "onDragEnd">;
}

/** Whether to show the focus, which no event tells of. */
const focusVisibility: UiStore<boolean> = { read: () => cogs_native.ui_focus_visible() };

/** Has the focused component render again if whether to show the focus changed; the app calls this once a frame. */
function checkFocusVisibility(): void {
    checkStore(focusVisibility);
}

/**
 * Makes an element something to press.
 *
 * @param options - What a click does, and whether it is disabled.
 * @returns Its state and the props for the element.
 *
 * @example
 * ```tsx
 * import { h, usePressable } from "@cogs/engine/ui";
 *
 * function Resume() {
 *     const { pressed, props } = usePressable({ onClick: () => closeMenu() });
 *     return <box width={120} height={44} fill={pressed ? DARK : LIGHT} {...props} />;
 * }
 * ```
 */
function usePressable(options: UiPressableOptions): UiPressable {
    const { onClick, disabled = false } = options;
    const [hovered, setHovered] = useState(false);
    const [pointer, setPointer] = useState<number | undefined>(undefined);
    const hover = (over: boolean): UiEventProps["onEnter"] => () => {
        setHovered(over);
    };
    return {
        hovered: hovered && !disabled,
        pressed: pointer !== undefined && !disabled,
        props: {
            interactive: true,
            onEnter: hover(true),
            onLeave: hover(false),
            onPress: (event) => {
                setPointer(event.id);
                return true;
            },
            onRelease: (event) => {
                setPointer((current) => (current === event.id ? undefined : current)); // not another finger's
                return true;
            },
            onClick: (event) => {
                if (!disabled) {
                    onClick?.(event);
                }
                return true;
            },
        },
    };
}

/**
 * Makes an element something keys and controllers can focus.
 *
 * @param options - Whether it asks for the focus, and whether it is disabled.
 * @returns Its state and the props for the element.
 *
 * @example
 * ```tsx
 * import { h, useFocusable, usePressable } from "@cogs/engine/ui";
 *
 * function Resume() {
 *     const press = usePressable({ onClick: () => closeMenu() });
 *     const focus = useFocusable({ autoFocus: true });
 *     return <box width={120} height={44} border={focus.focusVisible ? 2 : 0} {...press.props} {...focus.props} />;
 * }
 * ```
 */
function useFocusable(options: UiFocusableOptions = {}): UiFocusable {
    const { autoFocus = false, disabled = false } = options;
    const [focused, setFocused] = useState(false);
    const focusVisible = useStore("useFocusable", focusVisibility, (visible) => focused && visible);
    return {
        focused,
        focusVisible,
        props: {
            focusable: !disabled,
            autoFocus,
            onFocus: () => {
                setFocused(true);
                return true;
            },
            onBlur: () => {
                setFocused(false);
                return true;
            },
        },
    };
}

/**
 * Makes an element something to drag. One pointer drags it at a time.
 *
 * @param options - What the drag does, and whether it is disabled.
 * @returns Its state and the props for the element.
 *
 * @example
 * ```tsx
 * import { h, useDraggable } from "@cogs/engine/ui";
 *
 * function Handle(props: { move: (this: void, x: number) => void }) {
 *     const { dragging, props: drag } = useDraggable({ onDrag: (event) => props.move(event.x) });
 *     return <box width={44} height={44} opacity={dragging ? 0.8 : 1} {...drag} />;
 * }
 * ```
 */
function useDraggable(options: UiDraggableOptions): UiDraggable {
    const { onDragStart, onDrag, onDragEnd, disabled = false } = options;
    const [dragging, setDragging] = useState(false);
    const start = useRef<UiPointerEvent>();
    const follow = (event: UiPointerEvent, handler: UiDraggableOptions["onDrag"], ending: boolean): boolean => {
        const from = start.current;
        if (from?.id !== event.id) {
            return true;
        }
        if (ending) {
            start.current = undefined; // first, as the handler may throw
            setDragging(false);
        }
        if (!disabled) {
            handler?.(event, { x: event.x - from.x, y: event.y - from.y });
        }
        return true;
    };
    return {
        dragging: dragging && !disabled,
        props: {
            interactive: true,
            onDragStart: (event) => {
                if (!disabled && start.current === undefined) {
                    start.current = event;
                    setDragging(true);
                    onDragStart?.(event);
                }
                return true;
            },
            onDrag: (event) => follow(event, onDrag, false),
            onDragEnd: (event) => follow(event, onDragEnd, true),
        },
    };
}

export { checkFocusVisibility, useDraggable, useFocusable, usePressable };
export type {
    UiDraggable,
    UiDraggableOptions,
    UiDragOffset,
    UiFocusable,
    UiFocusableOptions,
    UiPressable,
    UiPressableOptions,
};
