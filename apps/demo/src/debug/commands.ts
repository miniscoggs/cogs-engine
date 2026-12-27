// Cog Catcher's console commands.

import { dispatchDebug } from "@cogs/engine/debug/actions";
import { defineCommand } from "@cogs/engine/debug/commands";
import type { CommandPrinter } from "@cogs/engine/debug/commands";
import { setValue } from "@cogs/engine/debug/tools/set_value";

import { screens } from "../control/app";
import type { DemoScreen, DemoScreensAction } from "../control/app";
import { LANES } from "../rules/cog_catcher";
import { removeCog, spawnCog } from "./actions";
import { gameState } from "./displays/session";

/** The screens that can be gone to: nothing leads back to the splash. */
type GotoScreen = Exclude<DemoScreen, "splash">;

const GOTO_SCREENS: readonly GotoScreen[] = ["menu", "settings", "controls", "game"];

// the app's own moves to each screen from the menu
const ROUTES: Record<GotoScreen, readonly DemoScreensAction["type"][]> = {
    menu: [],
    settings: ["openSettings"],
    controls: ["openSettings", "openControls"],
    game: ["play"],
};

const laneNames = Array.from({ length: LANES }, (_, lane) => tostring(lane));

/**
 * Sets the score or the lives, unless the value is below what the rules allow them in play.
 *
 * @param path - Which.
 * @param value - The new value.
 * @param least - The lowest it may be.
 * @param out - Prints the result.
 */
function setCount(path: "score" | "lives", value: number, least: number, out: CommandPrinter): void {
    if (value < least) {
        out(`${path} must be at least ${tostring(least)}`);
    } else if (gameState()?.phase !== "playing") {
        out(`${path}: the game is over`);
    } else if (dispatchDebug(setValue, { path, value })) {
        out(`${path} is now ${tostring(value)}`);
    }
}

defineCommand({
    name: "spawn",
    help: "adds a cog at the top of a lane",
    tier: "dev",
    args: [{ name: "lane", type: "choice", choices: laneNames }],
    run: ({ lane }, out) => {
        // asked first, as an action the rules throw on would stop the game
        if (gameState()?.phase !== "playing") {
            out("spawn: the game is over");
        } else if (dispatchDebug(spawnCog, { lane: tonumber(lane) ?? 0 })) {
            out(`spawned a cog in lane ${lane}, ${tostring(gameState()?.cogs.length)} in play`);
        }
    },
});

defineCommand({
    name: "remove",
    help: "takes a cog out of play",
    tier: "dev",
    args: [{ name: "cog", type: "choice", complete: () => gameState()?.cogs.map(({ id }) => tostring(id)) ?? [] }],
    run: ({ cog }, out) => {
        if (dispatchDebug(removeCog, { id: tonumber(cog) ?? 0 })) {
            out(`removed cog ${cog}, ${tostring(gameState()?.cogs.length)} in play`);
        }
    },
});

defineCommand({
    name: "score",
    help: "sets the score",
    tier: "dev",
    args: [{ name: "n", type: "int" }],
    run: ({ n }, out) => setCount("score", n, 0, out),
});

defineCommand({
    name: "lives",
    help: "sets the lives left",
    tier: "dev",
    args: [{ name: "n", type: "int" }],
    run: ({ n }, out) => setCount("lives", n, 1, out), // none left is a game over, which only play brings
});

defineCommand({
    name: "goto",
    help: "goes to a screen",
    tier: "dev",
    args: [{ name: "screen", type: "choice", choices: GOTO_SCREENS }],
    run: ({ screen }, out) => {
        if (screens.state.screen !== screen || screens.state.menuOpen) {
            screens.dispatch({ type: "recover" }); // to the menu, from anywhere
            for (const type of ROUTES[screen]) {
                screens.dispatch({ type });
            }
        }
        out(`on ${screens.state.screen}`);
    },
});
