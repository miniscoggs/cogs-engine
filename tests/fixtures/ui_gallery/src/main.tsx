// The widget gallery: one scene showing every widget, for tools/tests/ui_shots.py to photograph
// and tools/verify.py to press. It logs what is pressed.

import { defineControls, defineScene, startGame, viewMetrics } from "@cogs/engine";
import { defineGame } from "@cogs/engine/rules";
import { h } from "@cogs/engine/ui";
import type { UiNode, UiRoot } from "@cogs/engine/ui";

import Gallery from "./gallery";

const WIDE = 720; // dp from which two columns fit

const idleGame = defineGame({
    stateVersion: 1,
    initial: () => ({ moves: 0 }),
    apply: (state: { moves: number }, action: { type: "move" }): never[] => {
        state.moves += action.type === "move" ? 1 : 0;
        return [];
    },
    observe: (state: { moves: number }) => state,
    legalActions: () => [{ type: "move" as const }],
    terminal: () => false,
});

let root: UiRoot | undefined;

const gallery = defineScene(idleGame, {
    id: "gallery",
    contexts: ["ui"],
    assets: { cog: { texture: "sprites/cog" } },
    enter: (ctx) => {
        root = ctx.mount(view(ctx.assets.cog));
    },
    input: (ctx, event) => {
        if (event.type === "resize") {
            root?.update(view(ctx.assets.cog));
        }
    },
});

/**
 * Returns the gallery laid out for the window as it is.
 *
 * @param cog - The picture its images show.
 */
function view(cog: cogs_native.TextureHandle): UiNode {
    return <Gallery cog={cog} wide={viewMetrics().width >= WIDE} />;
}

// for the hint to name: nothing plays in the gallery
const controls = defineControls({
    contexts: { workshop: ["pause"] },
    presets: {
        keyboard: [{ id: "standard", bindings: { pause: ["P"] } }],
        controller: [{ id: "standard", bindings: { pause: ["pad:start"] } }],
    },
});

startGame({
    id: "ui-gallery",
    controls,
    title: "Widget gallery",
    designSize: { width: 1280, height: 720 },
    game: idleGame,
    seed: 1,
    scenes: [gallery],
    controller: () => ["gallery"],
});
