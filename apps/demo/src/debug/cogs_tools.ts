// Buttons in the `cogs` window that add and remove cogs.

import { dispatchDebug } from "@cogs/engine/debug/actions";
import * as imgui from "@cogs/engine/debug/imgui";

import { LANES } from "../rules/cog_catcher";
import { removeCog, spawnCog } from "./actions";
import { cogsDisplay } from "./displays/cogs";

cogsDisplay.tools = {
    drawControls: (state) => {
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
    },
    drawAction: (cog) => {
        if (imgui.smallButton("Remove")) {
            dispatchDebug(removeCog, { id: cog.id });
        }
    },
};
