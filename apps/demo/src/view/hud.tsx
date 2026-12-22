// The HUD: the score and lives, a pause button for pointers only, and the pause key.

import { Fragment, h, useEffect, useGameState, usePressable, useRef } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import type { ViewNode } from "@cogs/engine";
import { Hint } from "@cogs/engine/widgets/hint";
import { Label } from "@cogs/engine/widgets/label";
import { Panel } from "@cogs/engine/widgets/panel";
import { useTheme } from "@cogs/engine/widgets/theme";

import type { CogCatcherState } from "../rules/cog_catcher";
import t from "./strings";
import { DIMMED_LIFE, PRESSED_OPACITY, sizes } from "./theme";

const JUMP = { x: 1.3, y: 1.3 };
const JUMP_SECONDS = 0.24;

interface HudProps {
    cog: cogs_native.TextureHandle;
    pauseIcon: cogs_native.TextureHandle;
    /** Lives a new game starts with, an icon each. */
    lives: number;
    onPause: (this: void) => void;
}

/** The score, which jumps when it goes up. */
function Score(): UiNode {
    const score = useGameState((state: CogCatcherState) => state.score);
    const node = useRef<ViewNode>();
    const shown = useRef(score);
    useEffect(() => {
        if (score > shown.current) {
            if (node.current !== undefined) {
                node.current.scale = JUMP;
                node.current.tween({ scale: { x: 1, y: 1 } }, { duration: JUMP_SECONDS, easing: "backOut" });
            }
        }
        shown.current = score;
    }, [score]);
    return (
        <box ref={node}>
            <Label variant="heading">{t("score", { score })}</Label>
        </box>
    );
}

function Hud(props: HudProps): UiNode {
    const left = useGameState((state: CogCatcherState) => state.lives);
    const { spacing } = useTheme();
    const press = usePressable({ onClick: props.onPause });
    const margin = spacing.medium;
    const icons: number[] = [];
    for (let index = 0; index < props.lives; index++) {
        icons.push(index);
    }
    return (
        <>
            <Panel anchor="topLeft" offset={{ x: margin, y: margin }} padding="small">
                <Score />
                <box direction="row" gap={spacing.small} alignY="middle">
                    <Label>{t("lives")}</Label>
                    {icons.map((index) => (
                        <image key={index} texture={props.cog} width={sizes.life} height={sizes.life} opacity={index < left ? 1 : DIMMED_LIFE} />
                    ))}
                </box>
            </Panel>
            <box
                anchor="topRight"
                pivot="topRight"
                offset={{ x: -margin, y: margin }}
                width={sizes.pauseButton}
                height={sizes.pauseButton}
                opacity={press.pressed ? PRESSED_OPACITY : 1}
                {...press.props}
            >
                <image texture={props.pauseIcon} width="100%" height="100%" />
            </box>
            <box anchor="bottom" pivot="bottom" offset={{ x: 0, y: -margin }}>
                <Hint action="pause" text={(button) => t("pauseHint", { button })} />
            </box>
        </>
    );
}

export default Hud;
