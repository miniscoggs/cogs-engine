// The pause overlay: a dimmed panel over the frozen game, with a turning cog to show the view
// still runs while the clock is held.

import { createSprite, createText, defineScene } from "@cogs/engine";

import { pauseInput } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { BRASS, DESIGN_CENTRE, DESIGN_SIZE, designFrame, INK, SHADE } from "./layout";

const PAUSE_LAYER = 100; // over the gameplay HUD
const SPIN_SECONDS = 2; // per turn

const pause = defineScene(cogCatcherGame, {
    id: "pause",
    contexts: ["pausing"],
    assets: {
        cog: { texture: "sprites/cog" },
        font: { font: "fonts/inter" },
    },
    overlay: true,
    transition: { kind: "crossfade", duration: 0.15 },
    enter: (ctx) => {
        const screen = designFrame(ctx.screen);
        createSprite(screen, {
            size: { x: DESIGN_SIZE.width, y: DESIGN_SIZE.height },
            position: DESIGN_CENTRE,
            tint: { ...SHADE, a: 0.55 },
            layer: PAUSE_LAYER,
        });
        createSprite(screen, {
            size: { x: 560, y: 260 },
            position: DESIGN_CENTRE,
            tint: { r: 0.13, g: 0.15, b: 0.22, a: 0.95 },
            layer: PAUSE_LAYER + 1,
        });
        const cog = createSprite(screen, {
            texture: ctx.assets.cog,
            size: { x: 72, y: 72 },
            position: { x: DESIGN_CENTRE.x - 150, y: DESIGN_CENTRE.y - 34 },
            layer: PAUSE_LAYER + 2,
        });
        const centred = { horizontal: "centre", vertical: "middle", layer: PAUSE_LAYER + 2 } as const;
        createText(screen, {
            ...centred,
            font: ctx.assets.font,
            text: "Paused",
            size: 80,
            color: BRASS,
            position: { x: DESIGN_CENTRE.x + 40, y: DESIGN_CENTRE.y - 34 },
        });
        createText(screen, {
            ...centred,
            font: ctx.assets.font,
            text: "Press P, Esc or Space, or tap, to resume",
            size: 26,
            color: INK,
            position: { x: DESIGN_CENTRE.x, y: DESIGN_CENTRE.y + 70 },
        });
        ctx.run(
            (function* () {
                for (let turn = 1; ; turn++) {
                    yield cog.tween({ rotation: turn * 2 * Math.PI }, { duration: SPIN_SECONDS });
                }
            })(),
        );
    },
    input: (_ctx, event) => pauseInput(event),
});

export default pause;
