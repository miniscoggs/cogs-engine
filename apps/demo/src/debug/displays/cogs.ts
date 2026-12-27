// The `cogs` window: the round's figures and the cogs in play. In a build with the debug tools
// ../cogs_tools.ts adds buttons to it.

import { defineDisplay } from "@cogs/engine/debug/displays";
import * as imgui from "@cogs/engine/debug/imgui";

import type { CogCatcherCog, CogCatcherState } from "../../rules/cog_catcher";
import { gameState } from "./session";

interface CogsDisplayTools {
    /** Draws what goes above the cogs. */
    drawControls: (this: void, state: CogCatcherState) => void;
    /** Draws what is in a cog's last column. */
    drawAction: (this: void, cog: CogCatcherCog) => void;
}

const cogsDisplay: { tools?: CogsDisplayTools } = {};

/**
 * Draws the cogs as a table.
 *
 * @param cogs - The cogs in play.
 */
function drawCogs(cogs: readonly CogCatcherCog[]): void {
    const { tools } = cogsDisplay;
    const headers = tools === undefined ? ["id", "lane", "y"] : ["id", "lane", "y", "action"];
    if (!imgui.beginTable("cogs", headers.length)) {
        return;
    }
    imgui.tableHeaders(headers);
    for (const cog of cogs) {
        imgui.pushId(cog.id);
        imgui.tableNextRow();
        for (const value of [cog.id, cog.lane, cog.y]) {
            imgui.tableNextColumn();
            imgui.text(tostring(value));
        }
        if (tools !== undefined) {
            imgui.tableNextColumn();
            tools.drawAction(cog);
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
        cogsDisplay.tools?.drawControls(state);
        imgui.separator();
        // last, so the buttons stay put as cogs come and go
        drawCogs(state.cogs);
    },
});

export { cogsDisplay };
export type { CogsDisplayTools };
