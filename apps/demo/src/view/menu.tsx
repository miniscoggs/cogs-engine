// The main menu. Playing carries on the game under way, or starts a new one when it has ended.

import { defineScene, platform } from "@cogs/engine";
import { h } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";
import { Hint } from "@cogs/engine/widgets/hint";
import { Label } from "@cogs/engine/widgets/label";

import { bestScore, quitGame, screens } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { MenuPanel, Screen, themed } from "./screen";
import t from "./strings";

interface MainMenuProps {
    background: cogs_native.TextureHandle;
    best: number;
    onPlay: (this: void) => void;
    /** Absent where the platform cannot quit. */
    onQuit?: (this: void) => void;
}

function MainMenu(props: MainMenuProps): UiNode {
    return (
        <Screen background={props.background}>
            <MenuPanel title={t("title")}>
                <Label color="textMuted" textAlign="centre">{t("best", { score: props.best })}</Label>
                <Button label={t("play")} width="100%" onPress={props.onPlay} autoFocus />
                <Button label={t("settings")} width="100%" onPress={() => screens.dispatch({ type: "openSettings" })} />
                {props.onQuit !== undefined && <Button label={t("quit")} width="100%" onPress={props.onQuit} />}
                <Hint action="pause" text={(button) => t("pauseHint", { button })} />
            </MenuPanel>
        </Screen>
    );
}

const menu = defineScene(cogCatcherGame, {
    id: "menu",
    contexts: ["ui"],
    assets: { background: { texture: "sprites/background" } },
    overlay: true,
    preload: ["gameplay", "settings"],
    enter: (ctx) => {
        const play = (): void => {
            if (ctx.state.phase === "over") {
                ctx.dispatch({ type: "restart" });
            }
            screens.dispatch({ type: "play" });
        };
        ctx.mount(
            themed(
                <MainMenu
                    background={ctx.assets.background}
                    best={bestScore()}
                    onPlay={play}
                    onQuit={platform.supports("quit") ? quitGame : undefined}
                />,
            ),
        );
    },
});

export default menu;
