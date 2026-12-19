// Where Cog Catcher's pieces sit in the 1280x720 design area. The world camera looks at the
// design centre, so world and screen coordinates match until the camera shakes.

import type { ViewColor, ViewVec2 } from "@cogs/engine";

import { LANES } from "../rules/cog_catcher";

const DESIGN_SIZE = { width: 1280, height: 720 };
const DESIGN_CENTRE: ViewVec2 = { x: DESIGN_SIZE.width / 2, y: DESIGN_SIZE.height / 2 };
const LANE_SPACING = 180;
const LANE_WIDTH = 150;
const COG_TOP = 60; // a new cog's y on screen
const CATCH_LINE_Y = 600; // where a cog meets the catcher
const RULES_CATCH_LINE = 1000; // the rules' y at the catcher
const CATCHER_Y = 628;
const COG_SIZE = 72;
const PAUSE_BUTTON = { x: 1228, y: 52, size: 56 };

const INK: ViewColor = { r: 0.94, g: 0.93, b: 0.9, a: 1 };
const BRASS: ViewColor = { r: 0.84, g: 0.63, b: 0.23, a: 1 };
const SHADE: ViewColor = { r: 0.04, g: 0.05, b: 0.08, a: 1 };

/**
 * Returns a lane's centre x.
 *
 * @param lane - 0 to LANES - 1.
 */
function laneX(lane: number): number {
    return DESIGN_CENTRE.x + (lane - (LANES - 1) / 2) * LANE_SPACING;
}

/**
 * Returns the lane under a screen x, the nearest one when x is past the edges.
 *
 * @param x - Screen x.
 */
function laneAt(x: number): number {
    const lane = Math.round((x - DESIGN_CENTRE.x) / LANE_SPACING + (LANES - 1) / 2);
    return Math.max(0, Math.min(LANES - 1, lane));
}

/**
 * Returns the screen y of a cog at a rules y.
 *
 * @param rulesY - 0 at the top to 1000 at the catcher.
 */
function cogY(rulesY: number): number {
    return COG_TOP + (rulesY * (CATCH_LINE_Y - COG_TOP)) / RULES_CATCH_LINE;
}

/**
 * Returns whether a screen point is on the pause button.
 *
 * @param x - Screen x.
 * @param y - Screen y.
 */
function onPauseButton(x: number, y: number): boolean {
    return Math.abs(x - PAUSE_BUTTON.x) <= PAUSE_BUTTON.size / 2 && Math.abs(y - PAUSE_BUTTON.y) <= PAUSE_BUTTON.size / 2;
}

export {
    BRASS,
    CATCHER_Y,
    COG_SIZE,
    cogY,
    DESIGN_CENTRE,
    DESIGN_SIZE,
    INK,
    LANE_WIDTH,
    laneAt,
    laneX,
    onPauseButton,
    PAUSE_BUTTON,
    SHADE,
};
