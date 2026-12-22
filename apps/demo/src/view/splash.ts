// The splash: the title fades in over a turning cog, then the game starts after a moment or on
// confirm or a tap. It holds the clock while it shows, so no cog falls before play.

import { createSprite, createText, defineScene } from "@cogs/engine";

import { leaveSplash, splashInput } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { BRASS, DESIGN_CENTRE, DESIGN_SIZE, designFrame, INK } from "./layout";

const TITLE_FADE_SECONDS = 0.4;
const HOLD_SECONDS = 1.5;
const SPIN_SECONDS = 4; // per turn

const splash = defineScene(cogCatcherGame, {
    id: "splash",
    assets: {
        background: { texture: "sprites/background" },
        cog: { texture: "sprites/cog" },
        font: { font: "fonts/inter" },
    },
    overlay: true,
    preload: ["gameplay"],
    enter: (ctx) => {
        const screen = designFrame(ctx.screen);
        createSprite(screen, {
            texture: ctx.assets.background,
            size: { x: DESIGN_SIZE.width, y: DESIGN_SIZE.height },
            position: DESIGN_CENTRE,
        });
        const cog = createSprite(screen, {
            texture: ctx.assets.cog,
            size: { x: 160, y: 160 },
            position: { x: DESIGN_CENTRE.x, y: 230 },
            layer: 1,
        });
        const title = createText(screen, {
            font: ctx.assets.font,
            text: "Cog Catcher",
            size: 96,
            color: BRASS,
            horizontal: "centre",
            vertical: "middle",
            position: { x: DESIGN_CENTRE.x, y: 400 },
            opacity: 0,
            layer: 2,
        });
        const prompt = createText(screen, {
            font: ctx.assets.font,
            text: "Press Space or tap to start",
            size: 32,
            color: INK,
            horizontal: "centre",
            vertical: "middle",
            position: { x: DESIGN_CENTRE.x, y: 500 },
            opacity: 0,
            layer: 2,
        });
        ctx.run(
            (function* () {
                for (let turn = 1; ; turn++) {
                    yield cog.tween({ rotation: turn * 2 * Math.PI }, { duration: SPIN_SECONDS });
                }
            })(),
        );
        ctx.run(
            (function* () {
                prompt.tween({ opacity: 1 }, { duration: TITLE_FADE_SECONDS, delay: TITLE_FADE_SECONDS / 2 });
                yield title.tween({ opacity: 1 }, { duration: TITLE_FADE_SECONDS, easing: "quadOut" });
                yield HOLD_SECONDS;
                leaveSplash();
            })(),
        );
    },
    input: (_ctx, event) => splashInput(event),
});

export default splash;
