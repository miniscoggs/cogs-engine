// Turns input into the game's actions and the app's screen changes, one function per scene that
// takes input. It decides nothing the rules decide: an action they refuse changes nothing. The
// menus' buttons are not here: their components handle them.

import type { AppInputEvent } from "@cogs/engine";

import type { CogCatcherAction } from "../rules/cog_catcher";
import { laneAt } from "../view/layout";
import { screens } from "./app";

type Dispatch = (this: void, action: CogCatcherAction) => boolean;

/**
 * Returns whether an event is a press of an action.
 *
 * @param event - The event.
 * @param action - The action's name.
 */
function pressed(event: AppInputEvent, action: string): boolean {
    return event.type === "actionPressed" && event.action === action;
}

/**
 * Moves the catcher by key, button or a tap on a lane, and opens the pause menu.
 *
 * @param event - The event.
 * @param dispatch - Applies an action to the rules.
 */
function gameplayInput(event: AppInputEvent, dispatch: Dispatch): void {
    if (pressed(event, "pause")) {
        screens.dispatch({ type: "openMenu" });
    } else if (pressed(event, "left")) {
        dispatch({ type: "move", lanes: -1 });
    } else if (pressed(event, "right")) {
        dispatch({ type: "move", lanes: 1 });
    } else if (event.type === "pointerDown") {
        dispatch({ type: "moveTo", lane: laneAt(event.worldX) });
    }
}

/**
 * Starts a new game on confirm, which a tap is too, and opens the pause menu.
 *
 * @param event - The event.
 * @param dispatch - Applies an action to the rules.
 */
function gameOverInput(event: AppInputEvent, dispatch: Dispatch): void {
    if (pressed(event, "pause")) {
        screens.dispatch({ type: "openMenu" });
    } else if (pressed(event, "confirm")) {
        dispatch({ type: "restart" });
    }
}

/**
 * Closes the pause menu on the key that opens it.
 *
 * @param event - The event.
 */
function pauseInput(event: AppInputEvent): void {
    if (pressed(event, "pause")) {
        screens.dispatch({ type: "closeMenu" });
    }
}

export { gameOverInput, gameplayInput, pauseInput };
