// The JSX factory games compile to (tsconfig.base.json's jsxFactory), and the types of what it
// builds. Building an element calls no component; root.ts does, when it renders.

import type { ViewColor, ViewLayoutStyle, ViewNode } from "../view";
import type { UiEventProps } from "./events";
import type { UiRef } from "./hooks";

/** Tells an element apart from its siblings between renders. */
type UiKey = string | number;

/** What a component may return, or a JSX expression may hold as a child. */
type UiNode = UiElement | string | number | boolean | undefined | UiNode[];

/** A child that stays once booleans and empty values are dropped and arrays flattened. */
type UiChild = UiElement | string | number;

/** A function component. */
type UiComponent<Props = never> = (props: Props) => UiNode;

/** An element's props: what its tag was given, less `key`, plus its children. */
interface UiElementProps {
    [name: string]: unknown;
    children: UiChild[];
}

/** One JSX tag: a host element's name or a component, with its props. */
interface UiElement {
    type: string | UiComponent;
    key: UiKey | undefined;
    props: UiElementProps;
}

/** What every host element takes besides its layout. */
interface UiSharedProps extends UiEventProps {
    key?: UiKey;
    /** Holds the element's node while it is mounted, eg to tween it. */
    ref?: UiRef<ViewNode | undefined>;
    /** 0 to 1, multiplied down the tree. Default 1. */
    opacity?: number;
    /** Whether to draw it and what is inside; hidden, it keeps its space. Default true. */
    visible?: boolean;
    /** Orders drawing; what is inside does not take it on. Default 0. */
    layer?: number;
    /** Whether pointers can press it, which then stay away from the game. Default false. */
    interactive?: boolean;
    /** Whether keys and controllers can focus it. Default false. */
    focusable?: boolean;
    /** Takes the focus when its scope opens, before the first focusable element; needs `focusable`. */
    autoFocus?: boolean;
    /**
     * Confines pointers and focus to what is inside while it is mounted, eg for a dialog; the scope
     * drawn last wins. Default false.
     */
    scope?: boolean;
    /** Keeps pointers and focus off it and what is inside. Default false. */
    inert?: boolean;
}

/** The layout of an element with nothing laid out inside it. */
type UiLeafLayout = Omit<ViewLayoutStyle, "direction" | "padding" | "gap" | "alignX" | "alignY">;

/** The props of `<box>`: a rectangle, or without a fill or border just a group, laying out its children. */
interface UiBoxProps extends UiSharedProps, ViewLayoutStyle {
    /** Default none. */
    fill?: ViewColor;
    /** The corners' radius in dp. Default 0. */
    radius?: number;
    /** The border's width in dp, inside the edge. Default 0. */
    border?: number;
    /** Default black. */
    borderColor?: ViewColor;
    children?: UiNode;
}

/** The props of `<text>`. */
interface UiTextProps extends UiSharedProps, UiLeafLayout {
    font: cogs_native.FontHandle;
    /** The words, in place of children. */
    value?: string | number;
    /** The em size in dp. Default 16. */
    size?: number;
    /** Default white. */
    color?: ViewColor;
    /** How each line sits across the element. Default "left". */
    textAlign?: cogs_native.HorizontalAnchor;
    /** Whether a line too wide for the element breaks between words. Default true. */
    wrap?: boolean;
    /** Strings and numbers, joined. */
    children?: UiNode;
}

/** The props of `<image>`, which fills its box, so needs a width and a height. */
interface UiImageProps extends UiSharedProps, UiLeafLayout {
    /** Absent draws the tint alone. */
    texture?: cogs_native.TextureHandle;
    /** Default white. */
    tint?: ViewColor;
    children?: undefined;
}

declare global {
    // eslint-disable-next-line @typescript-eslint/no-namespace -- TypeScript reads JSX types here
    namespace JSX {
        type Element = UiElement;
        type ElementType = keyof IntrinsicElements | UiComponent;
        interface ElementChildrenAttribute {
            children: unknown;
        }
        interface IntrinsicAttributes {
            key?: UiKey;
        }
        interface IntrinsicElements {
            box: UiBoxProps;
            text: UiTextProps;
            image: UiImageProps;
        }
    }
}

/**
 * Appends a child to a flat list, dropping nil and booleans and flattening arrays, which may have
 * holes.
 *
 * @param children - The list to append to.
 * @param child - A child as JSX passed it.
 */
function appendChild(children: UiChild[], child: unknown): void {
    if (child === undefined || child === null || typeof child === "boolean") {
        return;
    }
    if (typeof child !== "object" || "type" in child) {
        children.push(child as UiChild);
        return;
    }
    let length = 0; // not .length, which stops at a hole
    for (const index in child as Record<number, unknown>) {
        length = Math.max(length, index as unknown as number); // a number in Lua
    }
    const items = child as unknown[];
    for (let index = 0; index < length; index++) {
        appendChild(children, items[index]);
    }
}

/**
 * Returns what a component returned, or a prop holds, as a flat list of children.
 *
 * @param node - The children.
 */
function flattenChildren(node: UiNode): UiChild[] {
    const children: UiChild[] = [];
    appendChild(children, node);
    return children;
}

/**
 * Builds the element for one JSX tag; the compiler calls it, so games import it without calling it.
 *
 * @param type - A host element's name or a component.
 * @param props - The tag's attributes, or undefined when it has none.
 * @param childArguments - The tag's children; when there are none, `props.children` is used.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 *
 * const title = <text key="title" font={font}>Castle</text>;
 * ```
 */
function h(
    type: string | UiComponent,
    props: Record<string, unknown> | undefined,
    ...childArguments: unknown[]
): UiElement {
    const count = select("#", ...childArguments); // counts nil children too
    const { key, children: childrenProp, ...rest } = props ?? {};
    const children: UiChild[] = [];
    if (count === 0) {
        appendChild(children, childrenProp);
    } else {
        for (let index = 0; index < count; index++) {
            appendChild(children, childArguments[index]);
        }
    }
    return { type, key: key as UiKey | undefined, props: { ...rest, children } };
}

/**
 * Groups children without a node of its own; `<>...</>` compiles to it.
 *
 * @param props - The fragment's children.
 *
 * @example
 * ```tsx
 * import { Fragment, h } from "@cogs/engine/ui";
 *
 * const lines = <><text font={font}>one</text><text font={font}>two</text></>;
 * ```
 */
function Fragment(props: { children?: UiNode }): UiNode {
    return props.children;
}

export { flattenChildren, Fragment, h };
export type {
    UiBoxProps,
    UiChild,
    UiComponent,
    UiElement,
    UiElementProps,
    UiImageProps,
    UiKey,
    UiNode,
    UiSharedProps,
    UiTextProps,
};
