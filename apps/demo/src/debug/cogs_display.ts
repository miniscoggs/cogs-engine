// The `cogs` window: the round's figures and the cogs in play, with buttons to add and remove them.

import { dispatchDebug } from "@cogs/engine/debug/actions";
import { defineDisplay } from "@cogs/engine/debug/displays";
import * as imgui from "@cogs/engine/debug/imgui";

import { LANES } from "../rules/cog_catcher";
import type { CogCatcherCog } from "../rules/cog_catcher";
import { removeCog, spawnCog } from "./actions";
import { gameState } from "./session";

/**
 * Draws the cogs as a table, each with a button that removes it.
 *
 * @param cogs - The cogs in play.
 */
function drawCogs(cogs: readonly CogCatcherCog[]): void {
    if (!imgui.beginTable("cogs", 4)) {
        return;
    }
    imgui.tableHeaders(["id", "lane", "y", "action"]);
    for (const cog of cogs) {
        imgui.pushId(cog.id);
        imgui.tableNextRow();
        for (const value of [cog.id, cog.lane, cog.y]) {
            imgui.tableNextColumn();
            imgui.text(tostring(value));
        }
        imgui.tableNextColumn();
        if (imgui.smallButton("Remove")) {
            dispatchDebug(removeCog, { id: cog.id });
        }
        imgui.popId();
    }
    imgui.endTable();
}

defineDisplay({
    name: "cogs",
    title: "Cogs",
    draw: () => {
        const state = gameState();
        if (state === undefined) {
            return;
        }
        imgui.text(`score ${tostring(state.score)}, lives ${tostring(state.lives)}, ${state.phase}`);
        imgui.beginDisabled(state.phase !== "playing");
        for (let lane = 0; lane < LANES; lane++) {
            if (lane > 0) {
                imgui.sameLine();
            }
            if (imgui.button(`Spawn ${tostring(lane)}`)) {
                dispatchDebug(spawnCog, { lane });
            }
        }
        imgui.endDisabled();
        imgui.separator();
        // last, so the buttons stay put as cogs come and go
        drawCogs(state.cogs);
    },
});
