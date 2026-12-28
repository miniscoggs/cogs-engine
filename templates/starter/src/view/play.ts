// The one scene: a sprite, and a line of text that shows the state.

import { createSprite, createText, defineScene, setCamera } from "@cogs/engine";
import type { FontHandle, ViewNode } from "@cogs/engine";

import { playInput } from "../control/controls";
import { tapGame } from "../rules/taps";

const SPRITE = "sprites/cog"; // assets/sprites/cog.png
const message = (taps: number) => `Taps: ${taps}`;
const CENTRE = { x: 640, y: 360 }; // of the design size that main.ts sets

let line: ViewNode | undefined;

/**
 * Returns how the line of text looks after a number of taps.
 *
 * @param font - The font to draw it in.
 * @param taps - The count to show.
 */
function lineStyle(font: FontHandle, taps: number) {
    return { font, text: message(taps), size: 64, horizontal: "centre", vertical: "middle" } as const;
}

const play = defineScene(tapGame, {
    id: "play",
    contexts: ["play"],
    assets: {
        sprite: { texture: SPRITE },
        font: { font: "fonts/inter" }, // comes with the engine
    },
    enter: (ctx, state) => {
        setCamera(CENTRE); // so that positions are from the top left of the design size
        createSprite(ctx.world, { texture: ctx.assets.sprite, size: { x: 256, y: 256 }, position: { x: 640, y: 300 } });
        line = createText(ctx.world, { ...lineStyle(ctx.assets.font, state.taps), position: { x: 640, y: 520 } });
    },
    on: {
        tapped: (ctx, event) => line?.setText(lineStyle(ctx.assets.font, event.taps)),
    },
    input: (ctx, event) => playInput(event, (action) => ctx.dispatch(action)),
    // the engine destroys what the scene created
    exit: () => {
        line = undefined;
    },
});

export default play;
