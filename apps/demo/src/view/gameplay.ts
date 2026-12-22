// Gameplay: cogs drawn between their last two ticks and spinning on real time, the catcher
// sliding between lanes, and the HUD over them. Game events add the flourishes: a click and sparks
// for a catch, a camera shake for a miss.

import { createSprite, defineScene, setCamera } from "@cogs/engine";
import type { SceneTask, TextureHandle, ViewNode, ViewVec2 } from "@cogs/engine";
import { h } from "@cogs/engine/ui";

import { gameplayInput, screens } from "../control";
import { cogCatcherGame, fallPerTick, LANES } from "../rules/cog_catcher";
import type { CogCatcherState } from "../rules/cog_catcher";
import Hud from "./hud";
import { CATCHER_Y, COG_SIZE, cogY, DESIGN_CENTRE, DESIGN_SIZE, LANE_WIDTH, laneX } from "./layout";
import { themed } from "./screen";

const SPIN_PER_SECOND = 2.5; // radians
const CATCHER_SLIDE_SECONDS = 0.12;
const SPARK_COUNT = 8;
const SPARK_SECONDS = 0.35;
const SHAKE_STEPS = 10;
const SHAKE_STEP_SECONDS = 0.03;
const SHAKE_DISTANCE = 14;
const BACKGROUND_MARGIN = 1.06; // past the design area, so a shake shows no edge

// layers in the world
const LANE_LAYER = 1;
const COG_LAYER = 2;
const CATCHER_LAYER = 3;
const SPARK_LAYER = 4;

/** The scene's live view, from enter to exit. */
interface GameplayView {
    cogs: Map<number, ViewNode>;
    catcher: ViewNode;
    /** Real seconds the scene has updated, for the cogs' spin. */
    spin: number;
    shake?: SceneTask;
}

let view: GameplayView | undefined;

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
        click: { sound: "audio/click" },
    },
    transition: { kind: "fade", duration: 0.6 },
    preload: ["pause", "gameover"],
    enter: (ctx, state) => {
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

        ctx.mount(
            themed(
                h(Hud, {
                    cog: ctx.assets.cog,
                    pauseIcon: ctx.assets.pause,
                    lives: cogCatcherGame.initial(1).lives,
                    onPause: () => screens.dispatch({ type: "openMenu" }),
                }),
            ),
        );

        view = { cogs: new Map(), catcher, spin: 0 };
    },
    update: (ctx, state, frame) => {
        if (view === undefined) {
            return;
        }
        view.spin += frame.delta;
        placeCogs(view, ctx.world, ctx.assets.cog, state, frame.alpha);
    },
    on: {
        catcherMoved: (_ctx, event) => {
            view?.catcher.tween({ position: { x: laneX(event.to), y: CATCHER_Y } }, { duration: CATCHER_SLIDE_SECONDS, easing: "quadOut" });
        },
        cogCaught: (ctx) => {
            if (view === undefined) {
                return;
            }
            ctx.audio.play(ctx.assets.click);
            throwSparks(ctx.world, ctx.assets.spark, { x: view.catcher.position.x, y: CATCHER_Y - 20 }, () => ctx.random());
        },
        cogMissed: (ctx) => {
            if (view === undefined) {
                return;
            }
            view.shake?.cancel();
            view.shake = ctx.run(shakeCamera(() => ctx.random()));
        },
        gameRestarted: (_ctx, _event, state) => {
            if (view === undefined) {
                return;
            }
            view.catcher.position = { x: laneX(state.catcherLane), y: CATCHER_Y };
        },
    },
    input: (ctx, event) => gameplayInput(event, (action) => ctx.dispatch(action)),
    // its tasks stop under another scene, which would leave a shake part way
    suspend: () => {
        view?.shake?.cancel();
        setCamera(DESIGN_CENTRE);
    },
    exit: () => {
        view = undefined;
        setCamera(DESIGN_CENTRE);
    },
});

export default gameplay;
