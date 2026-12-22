/** @noSelfInFile */

// The functions the ui module (engine/ui) adds to cogs_native, for games built with it. engine/ui
// reads the function names from this file as engine/game does from ../native.d.ts, so keep one
// declaration per line in the form `function name(`.
declare namespace cogs_native {
    /** One of nine points of a box. */
    type LayoutPoint = "topLeft" | "top" | "topRight" | "left" | "centre" | "right" | "bottomLeft" | "bottom" | "bottomRight";

    /**
     * A width or height: a number of dp, "fit" for the size of the children or text, "grow" for a
     * share of the space the siblings leave, or a percentage of the parent's inside.
     */
    type LayoutLength = number | "fit" | "grow" | `${number}%`;

    interface LayoutEdges {
        left?: number;
        top?: number;
        right?: number;
        bottom?: number;
    }

    /** How a node is laid out, in dp. */
    interface LayoutStyle {
        /** The way the children follow each other. Default "column". */
        direction?: "row" | "column";
        /** Between the edges and the children, in whole dp. Default 0. */
        padding?: number | LayoutEdges;
        /** Between children, in whole dp. Default 0. */
        gap?: number;
        /** Default "fit". */
        width?: LayoutLength;
        /** Default "fit". */
        height?: LayoutLength;
        /** The limits hold for every length but a percentage of a parent. */
        minWidth?: number;
        maxWidth?: number;
        minHeight?: number;
        maxHeight?: number;
        /** Where the children sit in the space they leave. Default "left" and "top". */
        alignX?: HorizontalAnchor;
        alignY?: VerticalAnchor;
        /**
         * For a layout root, a node whose parent has no style: the point of the safe area its pivot
         * goes to. Default "topLeft".
         */
        anchor?: LayoutPoint;
        /** The point of a layout root's own box. Default the same as the anchor. */
        pivot?: LayoutPoint;
        /** Moves a layout root from its anchor. */
        offset?: { x: number; y: number };
        /** Places a layout root in the whole window, not only the safe area. */
        edgeToEdge?: boolean;
    }

    /**
     * Replaces the node's layout style. Its position and size are worked out after the frame
     * function returns.
     */
    function node_set_layout(node: NodeHandle, style: LayoutStyle): void;
    /** Takes the style away; the node keeps the box it has. */
    function node_clear_layout(node: NodeHandle): void;
}
