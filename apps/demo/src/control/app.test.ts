import { describe, expect, it } from "@cogs/engine/testing";

import sceneStack from "../view/controller";
import { createScreens } from "./app";
import type { DemoScreensAction } from "./app";

/**
 * Returns the screens after some moves from the splash.
 *
 * @param moves - The moves, in order.
 */
function after(...moves: DemoScreensAction["type"][]) {
    const store = createScreens();
    for (const type of moves) {
        store.dispatch({ type });
    }
    return store.state;
}

describe("the demo's screens", () => {
    it("goes from the splash through the menu to the game and its pause menu", () => {
        expect(sceneStack(after(), false)).toEqual(["splash"]);
        expect(sceneStack(after("leaveSplash"), false)).toEqual(["menu"]);
        expect(sceneStack(after("leaveSplash", "play"), false)).toEqual(["gameplay"]);
        expect(sceneStack(after("leaveSplash", "play", "openMenu"), false)).toEqual(["gameplay", "pause"]);
        expect(sceneStack(after("leaveSplash", "play", "openMenu", "quitToMenu"), false)).toEqual(["menu"]);
    });

    it("shows the game over panel over a finished game, under no pause menu", () => {
        expect(sceneStack(after("leaveSplash", "play"), true)).toEqual(["gameplay", "gameover"]);
        expect(sceneStack(after("leaveSplash", "play", "openMenu"), true)).toEqual(["gameplay", "pause"]);
    });

    it("goes back from controls to settings to wherever settings was opened", () => {
        const fromMenu = after("leaveSplash", "openSettings", "openControls", "back");
        expect(sceneStack(fromMenu, false)).toEqual(["settings"]);
        expect(sceneStack(after("leaveSplash", "openSettings", "back"), false)).toEqual(["menu"]);
        const paused = after("leaveSplash", "play", "openMenu", "openSettings");
        expect(sceneStack(paused, false)).toEqual(["gameplay", "settings"]);
        expect(sceneStack(after("leaveSplash", "play", "openMenu", "openSettings", "back"), false)).toEqual(["gameplay", "pause"]);
    });

    it("recovers to the menu from anywhere", () => {
        expect(sceneStack(after("leaveSplash", "play", "openMenu", "recover"), false)).toEqual(["menu"]);
        expect(sceneStack(after("leaveSplash", "openSettings", "openControls", "recover"), false)).toEqual(["menu"]);
    });

    it("ignores a move the screen does not offer", () => {
        expect(after("play", "openMenu", "back").screen).toBe("splash");
        expect(after("leaveSplash", "play", "openSettings").screen).toBe("game");
        expect(after("leaveSplash", "openMenu").menuOpen).toBe(false);
    });
});
