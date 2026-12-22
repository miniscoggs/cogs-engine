// Gameplay: cogs drawn between their last two ticks and spinning on real time, the catcher
// sliding between lanes, the score and lives, and the game-over panel. Game events add the
// flourishes: a click, a bump and sparks for a catch, a camera shake and a dimmed life for a miss.

import { createNode, createSprite, createText, defineScene, setCamera } from "@cogs/engine";
import type { SceneTask, TextureHandle, ViewNode, ViewVec2 } from "@cogs/engine";

import { gameplayInput } from "../control";
import { cogCatcherGame, fallPerTick, LANES } from "../rules/cog_catcher";
import type { CogCatcherState } from "../rules/cog_catcher";
import label from "./label";
import {
    BRASS,
    CATCHER_Y,
    COG_SIZE,
    cogY,
    DESIGN_CENTRE,
    DESIGN_SIZE,
    designFrame,
    INK,
    LANE_WIDTH,
    laneX,
    PAUSE_BUTTON,
    SHADE,
} from "./layout";

const START_LIVES = 3;
const SPIN_PER_SECOND = 2.5; // radians
const CATCHER_SLIDE_SECONDS = 0.12;
const SPARK_COUNT = 8;
const SPARK_SECONDS = 0.35;
const SHAKE_STEPS = 10;
const SHAKE_STEP_SECONDS = 0.03;
const SHAKE_DISTANCE = 14;
const DIMMED_LIFE = 0.2;
const BACKGROUND_MARGIN = 1.06; // past the design area, so a shake shows no edge

// layers: the world's, then the screen's
const LANE_LAYER = 1;
const COG_LAYER = 2;
const CATCHER_LAYER = 3;
const SPARK_LAYER = 4;
const HUD_LAYER = 10;
const OVER_LAYER = 20;

/** The scene's live view, from enter to exit. */
interface GameplayView {
    cogs: Map<number, ViewNode>;
    catcher: ViewNode;
    score: ReturnType<typeof label>;
    lives: ViewNode[];
    over: ViewNode;
    overScore: ReturnType<typeof label>;
    /** Real seconds the scene has updated, for the cogs' spin. */
    spin: number;
    shake?: SceneTask;
}

let view: GameplayView | undefined;

/**
 * Returns the score as the HUD shows it.
 *
 * @param score - The score.
 */
function scoreText(score: number): string {
    return `Score ${tostring(score)}`;
}

/**
 * Shows the life icons for a number of lives left: the rest dimmed.
 *
 * @param lives - The icons.
 * @param left - Lives left.
 */
function showLives(lives: ViewNode[], left: number): void {
    lives.forEach((icon, index) => {
        icon.opacity = index < left ? 1 : DIMMED_LIFE;
    });
}

/**
 * Throws sparks out from a point; each fades and is destroyed.
 *
 * @param parent - The node to put them under.
 * @param texture - The spark sprite.
 * @param at - Where they start.
 * @param random - A cosmetic random number in [0, 1).
 */
function throwSparks(parent: ViewNode, texture: TextureHandle, at: ViewVec2, random: (this: void) => number): void {
    for (let index = 0; index < SPARK_COUNT; index++) {
        // an upward fan, each spark a little off its slot
        const angle = Math.PI + ((index + random()) / SPARK_COUNT) * Math.PI;
        const distance = 60 + random() * 60;
        const spark = createSprite(parent, { texture, size: { x: 28, y: 28 }, position: at, layer: SPARK_LAYER });
        spark.tween(
            { position: { x: at.x + Math.cos(angle) * distance, y: at.y + Math.sin(angle) * distance } },
            { duration: SPARK_SECONDS, easing: "quadOut" },
        );
        spark.tween({ opacity: 0 }, { duration: SPARK_SECONDS }).onFinish(() => spark.destroy());
    }
}

/**
 * Shakes the camera, dying away, then centres it.
 *
 * @param random - A cosmetic random number in [0, 1).
 */
function* shakeCamera(random: (this: void) => number): Generator<number, void, undefined> {
    for (let step = 0; step < SHAKE_STEPS; step++) {
        const reach = SHAKE_DISTANCE * (1 - step / SHAKE_STEPS);
        setCamera({ x: DESIGN_CENTRE.x + (random() * 2 - 1) * reach, y: DESIGN_CENTRE.y + (random() * 2 - 1) * reach });
        yield SHAKE_STEP_SECONDS;
    }
    setCamera(DESIGN_CENTRE);
}

/**
 * Places each cog between its last two ticks, creating nodes for new cogs and destroying those
 * the rules have settled.
 *
 * @param live - The view.
 * @param parent - The node new cogs go under.
 * @param texture - The cog sprite.
 * @param state - The game's state.
 * @param alpha - How far real time is between the last tick and the next.
 */
function placeCogs(live: GameplayView, parent: ViewNode, texture: TextureHandle, state: CogCatcherState, alpha: number): void {
    const seen = new Set<number>();
    // every cog fell this far on the last tick; a game that is over has stopped
    const fall = state.phase === "playing" ? fallPerTick(state.score) : 0;
    for (const cog of state.cogs) {
        seen.add(cog.id);
        let node = live.cogs.get(cog.id);
        if (node === undefined) {
            node = createSprite(parent, { texture, size: { x: COG_SIZE, y: COG_SIZE }, layer: COG_LAYER });
            live.cogs.set(cog.id, node);
        }
        const previous = Math.max(0, cog.y - fall);
        node.position = { x: laneX(cog.lane), y: cogY(previous + (cog.y - previous) * alpha) };
        node.rotation = live.spin * SPIN_PER_SECOND + cog.id;
    }
    for (const [id, node] of live.cogs) {
        if (!seen.has(id)) {
            node.destroy();
            live.cogs.delete(id);
        }
    }
}

const gameplay = defineScene(cogCatcherGame, {
    id: "gameplay",
    contexts: ["play", "pausing"],
    assets: {
        background: { texture: "sprites/background" },
        cog: { texture: "sprites/cog" },
        catcher: { texture: "sprites/catcher" },
        pause: { texture: "sprites/pause" },
        spark: { texture: "sprites/spark" },
        font: { font: "fonts/inter" },
        click: { sound: "audio/click" },
    },
    transition: { kind: "fade", duration: 0.6 },
    preload: ["pause"],
    enter: (ctx, state) => {
        const screen = designFrame(ctx.screen);
        setCamera(DESIGN_CENTRE);
        createSprite(ctx.world, {
            texture: ctx.assets.background,
            size: { x: DESIGN_SIZE.width * BACKGROUND_MARGIN, y: DESIGN_SIZE.height * BACKGROUND_MARGIN },
            position: DESIGN_CENTRE,
        });
        for (let lane = 0; lane < LANES; lane++) {
            createSprite(ctx.world, {
                size: { x: LANE_WIDTH, y: CATCHER_Y - cogY(0) + COG_SIZE },
                position: { x: laneX(lane), y: (cogY(0) + CATCHER_Y) / 2 },
                tint: { r: 1, g: 1, b: 1, a: 0.05 },
                layer: LANE_LAYER,
            });
        }
        const catcher = createSprite(ctx.world, {
            texture: ctx.assets.catcher,
            size: { x: 160, y: 48 },
            position: { x: laneX(state.catcherLane), y: CATCHER_Y },
            layer: CATCHER_LAYER,
        });

        const font = ctx.assets.font;
        const score = label(ctx, screen, { font, text: scoreText(state.score), position: { x: 36, y: 28 }, size: 44, color: INK, layer: HUD_LAYER });
        createText(screen, { font, text: "Lives", size: 28, color: INK, position: { x: 36, y: 88 }, layer: HUD_LAYER });
        const lives: ViewNode[] = [];
        for (let index = 0; index < START_LIVES; index++) {
            lives.push(
                createSprite(screen, {
                    texture: ctx.assets.cog,
                    size: { x: 30, y: 30 },
                    position: { x: 136 + index * 38, y: 104 },
                    layer: HUD_LAYER,
                }),
            );
        }
        showLives(lives, state.lives);
        createSprite(screen, {
            texture: ctx.assets.pause,
            size: { x: PAUSE_BUTTON.size, y: PAUSE_BUTTON.size },
            position: { x: PAUSE_BUTTON.x, y: PAUSE_BUTTON.y },
            opacity: 0.85,
            layer: HUD_LAYER,
        });

        const over = createNode(screen, { visible: state.phase === "over" });
        createSprite(over, {
            size: { x: DESIGN_SIZE.width, y: DESIGN_SIZE.height },
            position: DESIGN_CENTRE,
            tint: { ...SHADE, a: 0.6 },
            layer: OVER_LAYER,
        });
        const centred = { horizontal: "centre", vertical: "middle", layer: OVER_LAYER + 1 } as const;
        createText(over, { ...centred, font, text: "Game over", size: 88, color: BRASS, position: { x: DESIGN_CENTRE.x, y: 280 } });
        const overScore = label(ctx, over, { ...centred, font, text: scoreText(state.score), size: 44, color: INK, position: { x: DESIGN_CENTRE.x, y: 380 } });
        createText(over, { ...centred, font, text: "Press Space or tap to play again", size: 30, color: INK, position: { x: DESIGN_CENTRE.x, y: 460 } });

        view = { cogs: new Map(), catcher, score, lives, over, overScore, spin: 0 };
    },
    update: (ctx, state, frame) => {
        if (view === undefined) {
            return;
        }
        view.spin += frame.delta;
        placeCogs(view, ctx.world, ctx.assets.cog, state, frame.alpha);
        view.over.setVisible(state.phase === "over");
    },
    on: {
        catcherMoved: (_ctx, event) => {
            view?.catcher.tween({ position: { x: laneX(event.to), y: CATCHER_Y } }, { duration: CATCHER_SLIDE_SECONDS, easing: "quadOut" });
        },
        cogCaught: (ctx, event) => {
            if (view === undefined) {
                return;
            }
            ctx.audio.play(ctx.assets.click);
            view.score.setText(scoreText(event.score));
            const scoreNode = view.score.node;
            ctx.run(
                (function* () {
                    yield scoreNode.tween({ scale: { x: 1.3, y: 1.3 } }, { duration: 0.06, easing: "quadOut" });
                    yield scoreNode.tween({ scale: { x: 1, y: 1 } }, { duration: 0.18, easing: "backOut" });
                })(),
            );
            throwSparks(ctx.world, ctx.assets.spark, { x: view.catcher.position.x, y: CATCHER_Y - 20 }, () => ctx.random());
        },
        cogMissed: (ctx, event) => {
            if (view === undefined) {
                return;
            }
            showLives(view.lives, event.lives);
            view.shake?.cancel();
            view.shake = ctx.run(shakeCamera(() => ctx.random()));
        },
        gameOver: (_ctx, event) => {
            view?.overScore.setText(scoreText(event.score));
        },
        gameRestarted: (_ctx, _event, state) => {
            if (view === undefined) {
                return;
            }
            view.score.setText(scoreText(state.score));
            showLives(view.lives, state.lives);
            view.catcher.position = { x: laneX(state.catcherLane), y: CATCHER_Y };
        },
    },
    input: (ctx, event) => gameplayInput(ctx.state, event, (action) => ctx.dispatch(action)),
    exit: () => {
        view = undefined;
        setCamera(DESIGN_CENTRE);
    },
});

export default gameplay;
