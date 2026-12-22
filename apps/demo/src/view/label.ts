// A text whose words change.

import { createText, definePrefab } from "@cogs/engine";
import type { FontHandle, ViewColor, ViewVec2 } from "@cogs/engine";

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
    const node = createText(parent, props);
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
                node.setText({ ...props, text });
                shown = text;
            }
        },
    };
});

export default label;
export type { LabelProps };
