// The JSX factory games compile to (tsconfig.base.json's jsxFactory), and the types of what it
// builds. Building an element calls no component.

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

/** The props of `<box>`. */
interface UiBoxProps {
    key?: UiKey;
    children?: UiNode;
}

/** The props of `<text>`. */
interface UiTextProps {
    key?: UiKey;
    children?: UiNode;
}

/** The props of `<image>`. */
interface UiImageProps {
    key?: UiKey;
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
 * const title = <text key="title">Castle</text>;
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
 * const lines = <><text>one</text><text>two</text></>;
 * ```
 */
function Fragment(props: { children?: UiNode }): UiNode {
    return props.children;
}

export { Fragment, h };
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
};
