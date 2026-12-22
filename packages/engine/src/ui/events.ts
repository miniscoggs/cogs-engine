// UI events: each goes from the element it is for up through the elements around it, until a
// handler says it dealt with it.

import { guarded } from "../errors/guarded";
import type { ViewNode } from "../view";
import type { UiInstance } from "./instance";
import { containersUnder, findElement, topElements } from "./root";

/** Something that happened to an element. */
interface UiEvent {
    /** The node of the element it happened to, which may be inside the one handling it. */
    node: ViewNode;
}

/** What a pointer did to an element. */
interface UiPointerEvent extends UiEvent {
    /** 0 for the mouse, touches from 1. */
    id: number;
    touch: boolean;
    /** Screen coordinates in dp. */
    x: number;
    y: number;
}

/** A direction pressed, or repeating while held, on keys or a controller. */
interface UiNavEvent extends UiEvent {
    direction: cogs_native.UiDirection;
}

/** Handles an event; returning true keeps it from the elements around. */
type UiEventHandler<Event extends UiEvent> = (this: void, event: Event) => boolean | void;

/** Focuses an element of the top scope for a direction that finds none focused; false leaves it to the engine. */
type UiScopeEntry = (this: void) => boolean;

/** The event handlers every host element takes. Pointer events need `interactive` on the element or one inside. */
interface UiEventProps {
    /** A pointer went down on it, and is its own until let go. */
    onPress?: UiEventHandler<UiPointerEvent>;
    /** The pointer was let go, wherever it is by then. */
    onRelease?: UiEventHandler<UiPointerEvent>;
    /** Let go while still over it, or confirmed while focused with no `onConfirm` handling that. */
    onClick?: UiEventHandler<UiEvent>;
    /** The mouse came over it, or left. */
    onEnter?: UiEventHandler<UiPointerEvent>;
    onLeave?: UiEventHandler<UiPointerEvent>;
    /** The pressing pointer moved far enough to be a drag, moved on, and was let go. */
    onDragStart?: UiEventHandler<UiPointerEvent>;
    onDrag?: UiEventHandler<UiPointerEvent>;
    onDragEnd?: UiEventHandler<UiPointerEvent>;
    /** A press landed outside it, for an element with `scope`; never passed to the elements around. */
    onOutside?: UiEventHandler<UiPointerEvent>;
    onFocus?: UiEventHandler<UiEvent>;
    onBlur?: UiEventHandler<UiEvent>;
    /** Unhandled, it moves the focus. */
    onNav?: UiEventHandler<UiNavEvent>;
    onConfirm?: UiEventHandler<UiEvent>;
    onCancel?: UiEventHandler<UiEvent>;
}

const HANDLER_PROPS: Record<cogs_native.UiEventType, keyof UiEventProps> = {
    uiPress: "onPress",
    uiRelease: "onRelease",
    uiClick: "onClick",
    uiEnter: "onEnter",
    uiLeave: "onLeave",
    uiDragStart: "onDragStart",
    uiDrag: "onDrag",
    uiDragEnd: "onDragEnd",
    uiOutside: "onOutside",
    uiFocus: "onFocus",
    uiBlur: "onBlur",
    uiNav: "onNav",
    uiConfirm: "onConfirm",
    uiCancel: "onCancel",
};

/**
 * Returns whether an event from the frame batch is for the UI.
 *
 * @param event - The event.
 */
function isUiEvent(event: cogs_native.FrameEvent): event is cogs_native.FrameEvent & { type: cogs_native.UiEventType } {
    return event.type in HANDLER_PROPS;
}

/**
 * Calls an element's handler for an event, protected.
 *
 * @param element - The element.
 * @param name - The handler's prop.
 * @param event - What it is given.
 * @returns Whether it dealt with the event; one that threw did, so nothing else acts on half of it.
 */
function callHandler(element: UiInstance, name: keyof UiEventProps, event: UiEvent): boolean {
    const handler = element.element.props[name] as UiEventHandler<UiEvent> | undefined;
    if (handler === undefined || !element.mounted) {
        return false;
    }
    let handled = false;
    const returned = guarded(`${element.root.label} ${name}`, () => {
        handled = handler(event) === true;
    });
    return handled || !returned;
}

/**
 * Hands an event to an element, then to those around it, until one deals with it.
 *
 * @param from - The element it happened to.
 * @param name - The handler's prop.
 * @param event - The event.
 * @returns Whether one did.
 */
function bubble(from: UiInstance, name: keyof UiEventProps, event: UiEvent): boolean {
    for (let element: UiInstance | undefined = from; element !== undefined; element = element.host) {
        if (callHandler(element, name, event)) {
            return true;
        }
    }
    return false;
}

/**
 * Routes a direction, confirm or cancel to the focused element, else to the top scope. Both are
 * asked for now, as an event before it in the frame may have moved them.
 *
 * @param type - The event's type.
 * @param direction - For uiNav.
 * @param enterScope - Tried before the engine's own choice when a direction finds nothing focused.
 */
function routeAction(type: "uiNav" | "uiConfirm" | "uiCancel", direction: cogs_native.UiDirection, enterScope: UiScopeEntry | undefined): void {
    const focused = cogs_native.ui_focused();
    const target = focused === 0 ? cogs_native.ui_scope() : focused;
    const element = findElement(target);
    // a scene's scope is no element of its own, so its outermost ones are asked, last drawn first
    const starts = element === undefined ? topElements(containersUnder(target).flatMap((container) => container.children)).reverse() : [element];
    const name = HANDLER_PROPS[type];
    for (const start of starts) {
        const event = { node: start.node as ViewNode, direction: type === "uiNav" ? direction : undefined };
        if (bubble(start, name, event)) {
            return;
        }
    }
    if (type === "uiNav") {
        if (focused !== 0 || enterScope?.() !== true) {
            cogs_native.ui_move_focus(direction);
        }
    } else if (type === "uiConfirm" && focused !== 0 && element?.node !== undefined) {
        bubble(element, "onClick", { node: element.node });
    }
}

/**
 * Hands a ui event to the element it is for. One whose element is gone is dropped.
 *
 * @param event - The event, from the frame batch.
 * @param enterScope - Focuses an element of the top scope for a direction that finds none focused.
 */
function routeUiEvent(event: cogs_native.FrameEvent & { type: cogs_native.UiEventType }, enterScope?: UiScopeEntry): void {
    const type = event.type;
    if (type === "uiNav" || type === "uiConfirm" || type === "uiCancel") {
        routeAction(type, event.direction, enterScope);
        return;
    }
    const element = findElement(event.node);
    if (element?.node === undefined) {
        return;
    }
    const name = HANDLER_PROPS[type];
    if (type === "uiFocus" || type === "uiBlur") {
        bubble(element, name, { node: element.node });
        return;
    }
    // a table of its own, as the batch's is reused
    const pointer: UiPointerEvent = { node: element.node, id: event.id, touch: event.touch, x: event.x, y: event.y };
    if (type === "uiOutside") {
        callHandler(element, name, pointer);
    } else {
        bubble(element, name, pointer);
    }
}

export { isUiEvent, routeUiEvent };
export type { UiEvent, UiEventHandler, UiEventProps, UiNavEvent, UiPointerEvent };
