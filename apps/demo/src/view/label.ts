// A text whose words change: a node holding one text node, rebuilt on each change, so tweens on
// the outer node (eg a bump) carry on across changes.

import { createNode, createText, definePrefab } from "@cogs/engine";
import type { FontHandle, ViewColor, ViewNode, ViewVec2 } from "@cogs/engine";

/** What a label shows and where. */
interface LabelProps {
    font: FontHandle;
    text: string;
    position: ViewVec2;
    size: number;
    color?: ViewColor;
    horizontal?: "left" | "centre" | "right";
    vertical?: "top" | "middle" | "bottom";
    layer?: number;
}

const label = definePrefab((_ctx, parent, props: LabelProps) => {
    const node = createNode(parent, { position: props.position, layer: props.layer });
    /**
     * Makes the text node for some words.
     *
     * @param text - The words.
     */
    const build = (text: string): ViewNode =>
        createText(node, {
            font: props.font,
            text,
            size: props.size,
            color: props.color,
            horizontal: props.horizontal,
            vertical: props.vertical,
            layer: props.layer,
        });
    let current = build(props.text);
    let shown = props.text;
    return {
        node,
        /**
         * Shows other words; the same words change nothing.
         *
         * @param text - The words.
         */
        setText: (text: string): void => {
            if (text !== shown) {
                current.destroy();
                current = build(text);
                shown = text;
            }
        },
    };
});

export default label;
export type { LabelProps };
