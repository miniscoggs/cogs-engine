// Settings and controls, placeholders so far: a titled panel and the way back. Reached from the
// main menu, or from the pause menu with the game dimmed behind.

import { defineScene } from "@cogs/engine";
import { h } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";

import { screens } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { MenuPanel, Screen, themed } from "./screen";
import t from "./strings";

interface PlaceholderProps {
    background?: cogs_native.TextureHandle;
    title: string;
    children?: UiNode;
}

/** Goes back a screen. */
function back(): boolean {
    screens.dispatch({ type: "back" });
    return true;
}

function Placeholder(props: PlaceholderProps): UiNode {
    return (
        <Screen background={props.background} onCancel={back}>
            <MenuPanel title={props.title}>
                {props.children}
                <Button label={t("back")} width="100%" onPress={back} />
            </MenuPanel>
        </Screen>
    );
}

const settings = defineScene(cogCatcherGame, {
    id: "settings",
    contexts: ["ui"],
    assets: { background: { texture: "sprites/background" } },
    overlay: true,
    preload: ["controls"],
    enter: (ctx) => {
        ctx.mount(
            themed(
                <Placeholder background={screens.state.menuOpen ? undefined : ctx.assets.background} title={t("settings")}>
                    <Button label={t("controls")} width="100%" onPress={() => screens.dispatch({ type: "openControls" })} autoFocus />
                </Placeholder>,
            ),
        );
    },
});

const controlsScreen = defineScene(cogCatcherGame, {
    id: "controls",
    contexts: ["ui"],
    assets: { background: { texture: "sprites/background" } },
    overlay: true,
    enter: (ctx) => {
        ctx.mount(themed(<Placeholder background={screens.state.menuOpen ? undefined : ctx.assets.background} title={t("controls")} />));
    },
});

export { controlsScreen, settings };
