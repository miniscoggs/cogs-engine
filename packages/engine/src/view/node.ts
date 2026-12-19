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

interface ViewSpriteOptions extends ViewNodeOptions {
    /** The texture; absent draws the tint alone. */
    texture?: cogs_native.TextureHandle;
    size: ViewVec2;
    /** Default white. */
    tint?: ViewColor;
    /** The sprite's point at the node, 0 to 1 on each axis. Default the centre. */
    pivot?: ViewVec2;
}

interface ViewTextOptions extends ViewNodeOptions {
    font: cogs_native.FontHandle;
    text: string;
    /** The em size. Default 16. */
    size?: number;
    /** Default white. */
    color?: ViewColor;
    /** Which edges of the text's box sit at the node. Default the top left. */
    horizontal?: cogs_native.HorizontalAnchor;
    vertical?: cogs_native.VerticalAnchor;
}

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
     * Sets a sprite's tint or a text's colour.
     *
     * @param color - Straight alpha, each channel 0 to 1.
     */
    setTint(color: ViewColor): void {
        cogs_native.node_set_tint(this.handle, color.r, color.g, color.b, color.a);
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
    if (options.tint !== undefined) {
        node.setTint(options.tint);
    }
    const pivot = options.pivot ?? { x: 0.5, y: 0.5 };
    cogs_native.node_set_sprite(node.handle, options.texture ?? 0, options.size.x, options.size.y, pivot.x, pivot.y);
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
    if (options.color !== undefined) {
        node.setTint(options.color);
    }
    cogs_native.node_set_text(
        node.handle,
        options.font,
        options.size ?? 16,
        options.text,
        options.horizontal ?? "left",
        options.vertical ?? "top",
    );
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
export type { ViewNodeOptions, ViewParent, ViewSpriteOptions, ViewTextOptions, ViewVec2 };
