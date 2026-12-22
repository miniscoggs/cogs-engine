// Host elements: what <box>, <text> and <image> set on their node. Only the props that changed since
// the last render reach the engine, so a tween on a property the props leave alone runs on.

import type { ViewColor, ViewLayoutStyle, ViewNode } from "../view";
import { shallowEqual } from "./equal";
import type { UiBoxProps, UiElementProps, UiImageProps, UiTextProps } from "./jsx";

const WHITE: ViewColor = { r: 1, g: 1, b: 1, a: 1 };
const TRANSPARENT: ViewColor = { r: 0, g: 0, b: 0, a: 0 };
const NO_PROPS: UiElementProps = { children: [] };

const LAYOUT_PROPS: readonly (keyof ViewLayoutStyle)[] = [
    "direction",
    "padding",
    "gap",
    "width",
    "height",
    "minWidth",
    "maxWidth",
    "minHeight",
    "maxHeight",
    "alignX",
    "alignY",
    "anchor",
    "pivot",
    "offset",
    "edgeToEdge",
];
const BOX_SHAPE_PROPS: readonly (keyof UiBoxProps)[] = ["radius", "border", "borderColor"];
const TEXT_STYLE_PROPS: readonly (keyof UiTextProps)[] = ["font", "size", "textAlign", "wrap"];

/**
 * Returns whether any of the named props differ, tables such as colours by their fields.
 *
 * @param before - The last render's props.
 * @param after - This render's.
 * @param names - The props to compare.
 */
function differs(before: UiElementProps, after: UiElementProps, names: readonly string[]): boolean {
    return names.some((name) => !shallowEqual(before[name], after[name]));
}

/**
 * Returns the layout style among an element's props.
 *
 * @param props - The props.
 */
function layoutStyle(props: UiElementProps): ViewLayoutStyle {
    const style: Record<string, unknown> = {};
    for (const name of LAYOUT_PROPS) {
        style[name] = props[name];
    }
    return style;
}

/**
 * Returns a number as the player reads it: a whole one prints as 3, not 3.0.
 *
 * @param value - The number.
 */
function numberText(value: number): string {
    return tostring(math.tointeger(value) ?? value);
}

/**
 * Returns the words of a `<text>`: its value, or its children joined.
 *
 * @param props - The props.
 */
function textOf(props: UiElementProps): string {
    const parts = props.value === undefined ? props.children : [props.value];
    let text = "";
    for (const part of parts) {
        if (typeof part === "number") {
            text += numberText(part);
        } else if (typeof part === "string") {
            text += part;
        } else {
            throw new Error("ui: <text> takes only strings and numbers inside it");
        }
    }
    return text;
}

/**
 * Applies what every host element takes: layout, opacity, visibility, layer and input flags.
 *
 * @param node - The element's node.
 * @param before - The last render's props, or undefined for a new node.
 * @param after - This render's.
 */
function applyShared(node: ViewNode, before: UiElementProps | undefined, after: UiElementProps): void {
    const last = before ?? NO_PROPS;
    if (before === undefined || differs(before, after, LAYOUT_PROPS)) {
        node.setLayout(layoutStyle(after));
    }
    if (last.opacity !== after.opacity) {
        node.opacity = (after.opacity as number | undefined) ?? 1;
    }
    if (last.visible !== after.visible) {
        node.setVisible((after.visible as boolean | undefined) ?? true);
    }
    if (last.layer !== after.layer) {
        node.setLayer((after.layer as number | undefined) ?? 0);
    }
    if (last.interactive !== after.interactive) {
        cogs_native.node_set_interactive(node.handle, after.interactive === true);
    }
    if (last.focusable !== after.focusable) {
        cogs_native.node_set_focusable(node.handle, after.focusable === true);
    }
    if (last.scope !== after.scope) {
        cogs_native.node_set_scope(node.handle, after.scope === true);
    }
    if (last.inert !== after.inert) {
        cogs_native.node_set_inert(node.handle, after.inert === true);
    }
}

/**
 * Sets a node's tint when the prop holding it changed.
 *
 * @param node - The node.
 * @param before - The last colour.
 * @param after - The new one.
 * @param fallback - What no colour means.
 */
function applyTint(node: ViewNode, before: unknown, after: unknown, fallback: ViewColor): void {
    if (!shallowEqual(before, after)) {
        node.setTint((after as ViewColor | undefined) ?? fallback);
    }
}

/**
 * Returns whether a `<box>` draws anything, rather than only holding its children.
 *
 * @param props - The props.
 */
function drawsBox(props: UiElementProps): boolean {
    return props.fill !== undefined || BOX_SHAPE_PROPS.some((name) => props[name] !== undefined);
}

/**
 * Draws a `<box>`.
 *
 * @param node - The element's node.
 * @param before - The last render's props.
 * @param after - This render's.
 */
function applyBox(node: ViewNode, before: UiElementProps, after: UiElementProps): void {
    const drawn = drawsBox(before);
    if (!drawsBox(after)) {
        if (drawn) {
            cogs_native.node_clear_drawable(node.handle);
        }
        return;
    }
    const { fill, radius, border, borderColor } = after as UiBoxProps;
    if (!drawn || differs(before, after, BOX_SHAPE_PROPS)) {
        node.setBox({ cornerRadius: radius, borderWidth: border, borderColor });
    }
    if (!drawn) {
        node.setTint(fill ?? TRANSPARENT);
    } else {
        applyTint(node, before.fill, fill, TRANSPARENT);
    }
}

/**
 * Applies an element's props to its node, calling only the setters whose props changed.
 *
 * @param type - The host element's name.
 * @param node - Its node.
 * @param before - The last render's props, or undefined for a new node.
 * @param after - This render's.
 */
function applyHostProps(type: string, node: ViewNode, before: UiElementProps | undefined, after: UiElementProps): void {
    const last = before ?? NO_PROPS;
    applyShared(node, before, after);
    if (type === "box") {
        applyBox(node, last, after);
    } else if (type === "text") {
        const text = textOf(after);
        if (before === undefined || textOf(before) !== text || differs(before, after, TEXT_STYLE_PROPS)) {
            const { font, size, textAlign, wrap } = after as unknown as UiTextProps;
            node.setText({ font, text, size, textAlign, wrap });
        }
        applyTint(node, last.color, after.color, WHITE);
    } else if (type === "image") {
        if (before === undefined || before.texture !== after.texture) {
            node.setSprite({ texture: after.texture as UiImageProps["texture"] });
        }
        applyTint(node, last.tint, after.tint, WHITE);
    } else {
        throw new Error(`ui: there is no <${type}> element`);
    }
}

export { applyHostProps, numberText };
