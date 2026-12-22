// The splash: the title fades in over a turning cog, then the menu shows after a moment or on
// confirm or a tap. It holds the clock while it shows, so no cog falls before play.

import { defineScene, useInputLabel } from "@cogs/engine";
import type { ViewNode } from "@cogs/engine";
import { h, useEffect, useRef } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Label } from "@cogs/engine/widgets/label";

import { screens } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { Screen, themed } from "./screen";
import useSpin from "./spin";
import t from "./strings";
import { sizes } from "./theme";

const FADE_SECONDS = 0.4;
const HOLD_SECONDS = 1.5;
const SPIN_SECONDS = 4; // per turn

/** Leaves for the menu. */
function leave(): boolean {
    screens.dispatch({ type: "leaveSplash" });
    return true;
}

function Splash(props: { background: cogs_native.TextureHandle; cog: cogs_native.TextureHandle }): UiNode {
    const cog = useSpin(SPIN_SECONDS);
    const button = useInputLabel("ui.confirm");
    const words = useRef<ViewNode>();
    useEffect(() => {
        if (words.current !== undefined) {
            words.current.opacity = 0;
            words.current.tween({ opacity: 1 }, { duration: FADE_SECONDS, easing: "quadOut" });
        }
    }, []);
    return (
        <Screen background={props.background} interactive onClick={leave} onConfirm={leave}>
            <image ref={cog} texture={props.cog} width={sizes.logo} height={sizes.logo} />
            <box ref={words} width="100%" alignX="centre" gap={sizes.life}>
                <Label variant="title" textAlign="centre">{t("title")}</Label>
                <Label textAlign="centre">{button === undefined ? t("tapToStart") : t("pressToStart", { button })}</Label>
            </box>
        </Screen>
    );
}

const splash = defineScene(cogCatcherGame, {
    id: "splash",
    contexts: ["ui"],
    assets: {
        background: { texture: "sprites/background" },
        cog: { texture: "sprites/cog" },
    },
    overlay: true,
    preload: ["menu"],
    enter: (ctx) => {
        ctx.mount(themed(<Splash background={ctx.assets.background} cog={ctx.assets.cog} />));
        ctx.run(
            (function* () {
                yield FADE_SECONDS + HOLD_SECONDS;
                leave();
            })(),
        );
    },
});

export default splash;
