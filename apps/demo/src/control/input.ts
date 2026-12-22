// Turns input into the game's actions and the app's screen changes, one function per scene that
// takes input. It decides nothing the rules decide: an action they refuse changes nothing.

import type { AppInputEvent } from "@cogs/engine";

import type { CogCatcherAction, CogCatcherState } from "../rules/cog_catcher";
import { designPoint, laneAt, onPauseButton } from "../view/layout";
import { leaveSplash, setMenuOpen } from "./screens";

/** The actions and keys the demo binds, beside the engine's confirm and pointer actions. */
const DEMO_ACTIONS = {
    left: ["Left", "A"],
    right: ["Right", "D"],
    pause: ["P", "Escape"],
} as const;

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
 * Leaves the splash on confirm or a tap.
 *
 * @param event - The event.
 */
function splashInput(event: AppInputEvent): void {
    if (pressed(event, "confirm") || event.type === "pointerDown") {
        leaveSplash();
    }
}

/**
 * Moves the catcher by key or by tapping a lane, opens the pause menu, and restarts a finished
 * game on confirm or a tap.
 *
 * @param state - The game's state.
 * @param event - The event.
 * @param dispatch - Applies an action to the rules.
 */
function gameplayInput(state: CogCatcherState, event: AppInputEvent, dispatch: Dispatch): void {
    if (pressed(event, "pause") || (event.type === "pointerDown" && onPauseButton(designPoint(event.x, event.y)))) {
        setMenuOpen(true);
    } else if (state.phase === "over") {
        // a tap is also a confirm on touch screens; the second restart is refused
        if (pressed(event, "confirm") || event.type === "pointerDown") {
            dispatch({ type: "restart" });
        }
    } else if (pressed(event, "left")) {
        dispatch({ type: "move", lanes: -1 });
    } else if (pressed(event, "right")) {
        dispatch({ type: "move", lanes: 1 });
    } else if (event.type === "pointerDown") {
        dispatch({ type: "moveTo", lane: laneAt(designPoint(event.x, event.y).x) });
    }
}

/**
 * Closes the pause menu on its own keys, confirm or a tap anywhere.
 *
 * @param event - The event.
 */
function pauseInput(event: AppInputEvent): void {
    if (pressed(event, "pause") || pressed(event, "confirm") || event.type === "pointerDown") {
        setMenuOpen(false);
    }
}

export { DEMO_ACTIONS, gameplayInput, pauseInput, splashInput };
