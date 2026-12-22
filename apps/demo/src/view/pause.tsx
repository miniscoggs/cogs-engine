// The pause menu over the frozen game, with a turning cog to show the view still runs while the
// clock is held.

import { defineScene } from "@cogs/engine";
import { h } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";

import { pauseInput, screens } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { MenuPanel, Screen, themed } from "./screen";
import useSpin from "./spin";
import t from "./strings";
import { sizes } from "./theme";

const SPIN_SECONDS = 2; // per turn

/** Returns to the game. */
function resume(): boolean {
    screens.dispatch({ type: "closeMenu" });
    return true;
}

function PauseMenu(props: { cog: cogs_native.TextureHandle }): UiNode {
    const cog = useSpin(SPIN_SECONDS);
    return (
        <Screen onCancel={resume}>
            <MenuPanel title={t("paused")}>
                <image ref={cog} texture={props.cog} width={sizes.emblem} height={sizes.emblem} />
                <Button label={t("resume")} width="100%" onPress={resume} autoFocus />
                <Button label={t("settings")} width="100%" onPress={() => screens.dispatch({ type: "openSettings" })} />
                <Button label={t("quitToMenu")} width="100%" onPress={() => screens.dispatch({ type: "quitToMenu" })} />
            </MenuPanel>
        </Screen>
    );
}

const pause = defineScene(cogCatcherGame, {
    id: "pause",
    contexts: ["pausing", "ui"],
    assets: { cog: { texture: "sprites/cog" } },
    overlay: true,
    transition: { kind: "crossfade", duration: 0.15 },
    enter: (ctx) => {
        ctx.mount(themed(<PauseMenu cog={ctx.assets.cog} />));
    },
    input: (_ctx, event) => pauseInput(event),
});

export default pause;
