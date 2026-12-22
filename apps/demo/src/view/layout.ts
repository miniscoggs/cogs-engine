// Where Cog Catcher's pieces sit in the 1280x720 design area. The world camera looks at the
// design centre, so world and design coordinates match until the camera shakes. What a scene draws
// on the screen goes under a designFrame, which fits the design area to the window as the world's is.

import { createNode, viewMetrics } from "@cogs/engine";
import type { ViewColor, ViewNode, ViewVec2 } from "@cogs/engine";

import { LANES } from "../rules/cog_catcher";

const DESIGN_SIZE = { width: 1280, height: 720 };
const DESIGN_CENTRE: ViewVec2 = { x: DESIGN_SIZE.width / 2, y: DESIGN_SIZE.height / 2 };
const LANE_SPACING = 180;
const LANE_WIDTH = 150;
const COG_TOP = 60; // a new cog's y
const CATCH_LINE_Y = 600; // where a cog meets the catcher
const RULES_CATCH_LINE = 1000; // the rules' y at the catcher
const CATCHER_Y = 628;
const COG_SIZE = 72;
const PAUSE_BUTTON = { x: 1228, y: 52, size: 56 };

const INK: ViewColor = { r: 0.94, g: 0.93, b: 0.9, a: 1 };
const BRASS: ViewColor = { r: 0.84, g: 0.63, b: 0.23, a: 1 };
const SHADE: ViewColor = { r: 0.04, g: 0.05, b: 0.08, a: 1 };

let designFrames: ViewNode[] = [];

/** Returns where the design area sits on the screen: its top left in dp, and dp per design unit. */
function designFit(): { left: number; top: number; scale: number } {
    const { width, height } = viewMetrics();
    const scale = Math.min(width / DESIGN_SIZE.width, height / DESIGN_SIZE.height);
    return { left: (width - DESIGN_SIZE.width * scale) / 2, top: (height - DESIGN_SIZE.height * scale) / 2, scale };
}

/** Fits every live design frame to the window; call it on each resize event. */
function fitDesignFrames(): void {
    const { left, top, scale } = designFit();
    designFrames = designFrames.filter((frame) => !frame.destroyed);
    for (const frame of designFrames) {
        frame.position = { x: left, y: top };
        frame.scale = { x: scale, y: scale };
    }
}

/**
 * Creates a node whose children are placed in design coordinates.
 *
 * @param screen - A scene's screen node.
 */
function designFrame(screen: ViewNode): ViewNode {
    const frame = createNode(screen);
    designFrames.push(frame);
    fitDesignFrames();
    return frame;
}

/**
 * Returns a pointer's place in the design area.
 *
 * @param x - Screen x.
 * @param y - Screen y.
 */
function designPoint(x: number, y: number): ViewVec2 {
    const { left, top, scale } = designFit();
    return { x: (x - left) / scale, y: (y - top) / scale };
}

/**
 * Returns a lane's centre x.
 *
 * @param lane - 0 to LANES - 1.
 */
function laneX(lane: number): number {
    return DESIGN_CENTRE.x + (lane - (LANES - 1) / 2) * LANE_SPACING;
}

/**
 * Returns the lane under a design x, the nearest one when x is past the edges.
 *
 * @param x - Design x.
 */
function laneAt(x: number): number {
    const lane = Math.round((x - DESIGN_CENTRE.x) / LANE_SPACING + (LANES - 1) / 2);
    return Math.max(0, Math.min(LANES - 1, lane));
}

/**
 * Returns the design y of a cog at a rules y.
 *
 * @param rulesY - 0 at the top to 1000 at the catcher.
 */
function cogY(rulesY: number): number {
    return COG_TOP + (rulesY * (CATCH_LINE_Y - COG_TOP)) / RULES_CATCH_LINE;
}

/**
 * Returns whether a point is on the pause button.
 *
 * @param point - A point in the design area.
 */
function onPauseButton(point: ViewVec2): boolean {
    const reach = PAUSE_BUTTON.size / 2;
    return Math.abs(point.x - PAUSE_BUTTON.x) <= reach && Math.abs(point.y - PAUSE_BUTTON.y) <= reach;
}

export {
    BRASS,
    CATCHER_Y,
    COG_SIZE,
    cogY,
    DESIGN_CENTRE,
    DESIGN_SIZE,
    designFrame,
    designPoint,
    fitDesignFrames,
    INK,
    LANE_WIDTH,
    laneAt,
    laneX,
    onPauseButton,
    PAUSE_BUTTON,
    SHADE,
};
