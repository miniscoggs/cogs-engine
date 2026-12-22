// The settings and controls scenes. Reached from the main menu, or from the pause menu with the
// game dimmed behind.

import { defineScene, viewMetrics } from "@cogs/engine";
import type { TextureHandle, ViewMetrics } from "@cogs/engine";
import { h } from "@cogs/engine/ui";
import type { UiNode, UiRoot } from "@cogs/engine/ui";

import { screens } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import ControlsPage from "./controls_page";
import { themed } from "./screen";
import SettingsPage from "./settings_page";

/**
 * Makes the scene of a page that lays itself out for the window, and again whenever that changes.
 *
 * @param id - The scene's id.
 * @param preload - The scenes it leads to.
 * @param page - Returns the page, given what is behind it and the window.
 */
function pageScene(
    id: string,
    preload: string[],
    page: (this: void, background: TextureHandle | undefined, metrics: ViewMetrics) => UiNode,
) {
    let root: UiRoot | undefined;
    const view = (background: TextureHandle): UiNode => themed(page(screens.state.menuOpen ? undefined : background, viewMetrics()));
    return defineScene(cogCatcherGame, {
        id,
        contexts: ["ui"],
        assets: { background: { texture: "sprites/background" } },
        overlay: true,
        preload,
        enter: (ctx) => {
            root = ctx.mount(view(ctx.assets.background));
        },
        input: (ctx, event) => {
            if (event.type === "resize") {
                root?.update(view(ctx.assets.background));
            }
        },
    });
}

const settingsScreen = pageScene("settings", ["controls"], (background, metrics) => (
    <SettingsPage background={background} metrics={metrics} />
));

const controlsScreen = pageScene("controls", [], (background, metrics) => (
    <ControlsPage background={background} metrics={metrics} />
));

export { controlsScreen, settingsScreen };
