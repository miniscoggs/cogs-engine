// View nodes: thin wrappers over the engine's view tree. Every property read is a query to the
// engine and every write a call, so a wrapper holds nothing but its handle.

import { startTween } from "./tween";
import type { ViewColor, ViewTween, ViewTweenOptions, ViewTweenTarget } from "./tween";

/** A point or size in a root's units. */
interface ViewVec2 {
    x: number;
    y: number;
}

/** Where a node goes: a parent node, or the top of the world or screen tree. */
type ViewParent = ViewNode | cogs_native.RootName;

/** Placement shared by every create function. */
interface ViewNodeOptions {
    position?: ViewVec2;
    rotation?: number;
    scale?: ViewVec2;
    opacity?: number;
    visible?: boolean;
    layer?: number;
}

/** A sprite to draw at a node. A node with a size of its own is filled by it, ignoring size and pivot. */
interface ViewSpriteStyle {
    /** The texture; absent draws the tint alone. */
    texture?: cogs_native.TextureHandle;
    /** Needed unless the node has a size. */
    size?: ViewVec2;
    /** Default the node's current tint, white at first. */
    tint?: ViewColor;
    /** The sprite's point at the node, 0 to 1 on each axis. Default the centre. */
    pivot?: ViewVec2;
}

interface ViewSpriteOptions extends ViewNodeOptions, ViewSpriteStyle {
    size: ViewVec2;
}

/** Text to draw at a node, or inside its box when it has a size. */
interface ViewTextStyle {
    font: cogs_native.FontHandle;
    text: string;
    /** The em size. Default 16. */
    size?: number;
    /** Default the node's current tint, white at first. */
    color?: ViewColor;
    /** Which edges of the text's box sit at the node. Default the top left. */
    horizontal?: cogs_native.HorizontalAnchor;
    vertical?: cogs_native.VerticalAnchor;
    /** On a node with a layout: how each line sits across the node, in place of `horizontal`. */
    textAlign?: cogs_native.HorizontalAnchor;
    /** On a node with a layout: whether a line too wide for it breaks between words. Default true. */
    wrap?: boolean;
}

interface ViewTextOptions extends ViewNodeOptions, ViewTextStyle {}

/** A rounded rectangle filling a node's size. */
interface ViewBoxStyle {
    /** Default the node's current tint, white at first. */
    fill?: ViewColor;
    /** Default 0. */
    cornerRadius?: number;
    /** Drawn inside the edge. Default 0. */
    borderWidth?: number;
    /** Default black. */
    borderColor?: ViewColor;
}

/** How a node is laid out, in dp; see {@link ViewNode.setLayout}. */
type ViewLayoutStyle = cogs_native.LayoutStyle;

const BLACK: ViewColor = { r: 0, g: 0, b: 0, a: 1 };

/** A node in the engine's view tree, by handle. Using it once destroyed is an error. */
class ViewNode {
    readonly handle: cogs_native.NodeHandle;

    /**
     * Wraps a node handle from the engine.
     *
     * @param handle - The handle.
     */
    constructor(handle: cogs_native.NodeHandle) {
        this.handle = handle;
    }

    /** Relative to the parent. */
    get position(): ViewVec2 {
        const [x, y] = cogs_native.node_position(this.handle);
        return { x, y };
    }
    set position(value: ViewVec2) {
        cogs_native.node_set_position(this.handle, value.x, value.y);
    }

    /** The position in its root's coordinates, the parents' transforms applied. */
    get worldPosition(): ViewVec2 {
        const [x, y] = cogs_native.node_world_position(this.handle);
        return { x, y };
    }

    /** Radians, clockwise on screen. */
    get rotation(): number {
        return cogs_native.node_rotation(this.handle);
    }
    set rotation(value: number) {
        cogs_native.node_set_rotation(this.handle, value);
    }

    get scale(): ViewVec2 {
        const [x, y] = cogs_native.node_scale(this.handle);
        return { x, y };
    }
    set scale(value: ViewVec2) {
        cogs_native.node_set_scale(this.handle, value.x, value.y);
    }

    /** The node's box, or undefined when it has none. */
    get size(): ViewVec2 | undefined {
        const [x, y] = cogs_native.node_size(this.handle);
        return x === undefined || y === undefined ? undefined : { x, y };
    }

    /** The node's own, multiplied down the tree when drawn. */
    get opacity(): number {
        return cogs_native.node_opacity(this.handle);
    }
    set opacity(value: number) {
        cogs_native.node_set_opacity(this.handle, value);
    }

    /** False until destroyed, then true; never an error. */
    get destroyed(): boolean {
        return !cogs_native.node_alive(this.handle);
    }

    /**
     * Gives the node a box: its position becomes the box's top left, its drawable fills the box, and
     * it rotates and scales about the box's centre.
     *
     * @param size - The box's size; undefined takes it away.
     */
    setSize(size: ViewVec2 | undefined): void {
        cogs_native.node_set_size(this.handle, size?.x, size?.y);
    }

    /**
     * Shows or hides the node and its subtree.
     *
     * @param visible - Whether to draw it.
     */
    setVisible(visible: boolean): void {
        cogs_native.node_set_visible(this.handle, visible);
    }

    /**
     * Sets the layer, which orders drawing within a root; ties go to tree order.
     *
     * @param layer - Any whole number.
     */
    setLayer(layer: number): void {
        cogs_native.node_set_layer(this.handle, layer);
    }

    /**
     * Sets a sprite's tint, a text's colour or a box's fill.
     *
     * @param color - Straight alpha, each channel 0 to 1.
     */
    setTint(color: ViewColor): void {
        cogs_native.node_set_tint(this.handle, color.r, color.g, color.b, color.a);
    }

    /**
     * Draws a sprite at the node, in place of what it drew.
     *
     * @param style - The sprite.
     */
    setSprite(style: ViewSpriteStyle): void {
        if (style.tint !== undefined) {
            this.setTint(style.tint);
        }
        const size = style.size ?? { x: 0, y: 0 };
        const pivot = style.pivot ?? { x: 0.5, y: 0.5 };
        cogs_native.node_set_sprite(this.handle, style.texture ?? 0, size.x, size.y, pivot.x, pivot.y);
    }

    /**
     * Draws text at the node, in place of what it drew, eg the same style with other words.
     *
     * @param style - The text and how it looks; what is left out takes its default.
     */
    setText(style: ViewTextStyle): void {
        if (style.color !== undefined) {
            this.setTint(style.color);
        }
        cogs_native.node_set_text(
            this.handle,
            style.font,
            style.size ?? 16,
            style.text,
            style.textAlign ?? style.horizontal ?? "left",
            style.vertical ?? "top",
            style.wrap ?? true,
        );
    }

    /**
     * Fills the node's size with a rounded, bordered rectangle, in place of what it drew. A node
     * without a size draws none.
     *
     * @param style - The box.
     *
     * @example
     * ```ts
     * import { createNode } from "@cogs/engine";
     *
     * const panel = createNode("screen", { position: { x: 16, y: 16 } });
     * panel.setSize({ x: 240, y: 80 });
     * panel.setBox({ fill: { r: 0.1, g: 0.1, b: 0.15, a: 1 }, cornerRadius: 12 });
     * ```
     */
    setBox(style: ViewBoxStyle): void {
        if (style.fill !== undefined) {
            this.setTint(style.fill);
        }
        const border = style.borderColor ?? BLACK;
        cogs_native.node_set_box(this.handle, style.cornerRadius ?? 0, style.borderWidth ?? 0, border.r, border.g, border.b, border.a);
    }

    /**
     * Has the engine work out the node's position and size, over any set by hand, whenever something
     * they depend on changes. Children with a style are laid out inside it, and a node whose parent
     * has none is placed against the window, so belongs under the screen root. The box is ready once
     * the frame's hooks have run. Needs the app built with the `ui` module.
     *
     * @param style - The whole style, replacing the last; undefined stops laying the node out, which
     * keeps the box it has; children that still have a style are then placed against the window.
     *
     * @example
     * ```ts
     * import { createNode } from "@cogs/engine";
     *
     * const bar = createNode("screen");
     * bar.setLayout({ anchor: "bottom", direction: "row", padding: 8, gap: 8 });
     * for (let slot = 0; slot < 3; slot++) {
     *     createNode(bar).setLayout({ width: 44, height: 44 });
     * }
     * ```
     */
    setLayout(style: ViewLayoutStyle | undefined): void {
        if (style === undefined) {
            cogs_native.node_clear_layout(this.handle);
        } else {
            cogs_native.node_set_layout(this.handle, style);
        }
    }

    /**
     * Moves the node, with its subtree, to the end of another parent's children.
     *
     * @param parent - The new parent.
     */
    setParent(parent: ViewParent): void {
        cogs_native.node_set_parent(this.handle, parentHandle(parent));
    }

    /**
     * Animates one property towards a target on real time, replacing any tween already on it.
     *
     * @param target - The property and its target, eg `{ opacity: 0 }`.
     * @param options - Duration, delay and easing.
     * @returns The tween.
     *
     * @example
     * ```ts
     * import { createSprite } from "@cogs/engine";
     *
     * const box = createSprite("screen", { size: { x: 32, y: 32 } });
     * box.tween({ position: { x: 200, y: 100 } }, { duration: 0.4, easing: "quadOut" });
     * ```
     */
    tween(target: ViewTweenTarget, options: ViewTweenOptions): ViewTween {
        return startTween(this.handle, target, options);
    }

    /** Destroys the node, its subtree and their tweens. */
    destroy(): void {
        cogs_native.node_destroy(this.handle);
    }
}

/**
 * Returns the handle of a parent.
 *
 * @param parent - A node or a root name.
 */
function parentHandle(parent: ViewParent): cogs_native.NodeHandle {
    return typeof parent === "string" ? cogs_native.node_root(parent) : parent.handle;
}

/**
 * Applies the shared placement options to a new node.
 *
 * @param node - The node.
 * @param options - The options given.
 */
function place(node: ViewNode, options: ViewNodeOptions): void {
    if (options.position !== undefined) {
        node.position = options.position;
    }
    if (options.rotation !== undefined) {
        node.rotation = options.rotation;
    }
    if (options.scale !== undefined) {
        node.scale = options.scale;
    }
    if (options.opacity !== undefined) {
        node.opacity = options.opacity;
    }
    if (options.visible !== undefined) {
        node.setVisible(options.visible);
    }
    if (options.layer !== undefined) {
        node.setLayer(options.layer);
    }
}

/**
 * Creates an empty node, eg to group others and move them together.
 *
 * @param parent - A node, or "world" or "screen" for the top of a tree.
 * @param options - Its placement.
 * @returns The node.
 *
 * @example
 * ```ts
 * import { createNode } from "@cogs/engine";
 *
 * const board = createNode("world", { position: { x: 0, y: -40 } });
 * ```
 */
function createNode(parent: ViewParent, options: ViewNodeOptions = {}): ViewNode {
    const node = new ViewNode(cogs_native.node_create(parentHandle(parent)));
    place(node, options);
    return node;
}

/**
 * Creates a node that draws a sprite: a texture, or a tinted rectangle without one.
 *
 * @param parent - A node, or "world" or "screen" for the top of a tree.
 * @param options - The sprite and its placement.
 * @returns The node.
 *
 * @example
 * ```ts
 * import { assets, createSprite } from "@cogs/engine";
 *
 * const cog = assets.loadTexture("sprites/cog");
 * createSprite("world", { texture: cog, size: { x: 64, y: 64 } });
 * ```
 */
function createSprite(parent: ViewParent, options: ViewSpriteOptions): ViewNode {
    const node = createNode(parent, options);
    node.setSprite(options);
    return node;
}

/**
 * Creates a node that draws a line of text in an MSDF font.
 *
 * @param parent - A node, or "world" or "screen" for the top of a tree.
 * @param options - The text, font and placement.
 * @returns The node.
 *
 * @example
 * ```ts
 * import { assets, createText } from "@cogs/engine";
 *
 * const font = assets.loadFont("fonts/inter");
 * createText("screen", { font, text: "Score 0", size: 24, position: { x: 16, y: 16 } });
 * ```
 */
function createText(parent: ViewParent, options: ViewTextOptions): ViewNode {
    const node = createNode(parent, options);
    node.setText(options);
    return node;
}

/**
 * Points the world camera: the world point at the centre of the design area, and how many design
 * pixels a world unit covers.
 *
 * @param position - The world point to centre.
 * @param zoom - Above 0. Default 1.
 */
function setCamera(position: ViewVec2, zoom = 1): void {
    cogs_native.app_set_camera(position.x, position.y, zoom);
}

export { createNode, createSprite, createText, setCamera, ViewNode };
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
};
