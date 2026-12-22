// Where Cog Catcher's pieces sit in the world, the 1280x720 design area. The camera looks at its
// centre, so world and design coordinates match until the camera shakes.

import type { ViewVec2 } from "@cogs/engine";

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

export { CATCHER_Y, COG_SIZE, cogY, DESIGN_CENTRE, DESIGN_SIZE, LANE_WIDTH, laneAt, laneX };
