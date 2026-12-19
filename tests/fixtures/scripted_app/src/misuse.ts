// Calls the engine wrongly on purpose, for the tests that expect a mapped error.

import { assets, createNode } from "@cogs/engine";
import type { NodeHandle } from "@cogs/engine";

/** Destroys a node, then moves it. */
function moveDestroyedNode(): void {
    const node = createNode("screen");
    node.destroy();
    node.position = { x: 1, y: 2 };
}

/** Passes a texture handle where a node is wanted. */
function useTextureAsNode(): void {
    const texture = assets.loadTexture("sprites/cog");
    cogs_native.node_set_position(texture as unknown as NodeHandle, 0, 0);
}

export { moveDestroyedNode, useTextureAsNode };
