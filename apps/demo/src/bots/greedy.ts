// A bot for Cog Catcher that steps towards the lane of the lowest cog.

import type { CogCatcherAction, CogCatcherObservation } from "../rules/cog_catcher";

/**
 * Picks the move that closes on the lowest cog's lane, or undefined when there is nothing to chase
 * or no such move is legal. Sees only an observation and the legal actions.
 *
 * @param observation - What the player sees.
 * @param legalActions - The actions the player may take now.
 */
function greedyAction(
    observation: CogCatcherObservation,
    legalActions: CogCatcherAction[],
): CogCatcherAction | undefined {
    let lowest = observation.cogs[0];
    for (const cog of observation.cogs) {
        if (lowest === undefined || cog.y > lowest.y) {
            lowest = cog;
        }
    }
    if (lowest === undefined || lowest.lane === observation.catcherLane) {
        return undefined;
    }
    const lanes = lowest.lane > observation.catcherLane ? 1 : -1;
    return legalActions.find((action) => action.type === "move" && action.lanes === lanes);
}

export { greedyAction };
