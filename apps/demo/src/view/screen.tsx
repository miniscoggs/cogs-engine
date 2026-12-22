// What the demo's screens share: its theme, a full window behind them and a titled panel.

import { h, Fragment } from "@cogs/engine/ui";
import type { UiBoxProps, UiNode } from "@cogs/engine/ui";
import { Label } from "@cogs/engine/widgets/label";
import { Panel } from "@cogs/engine/widgets/panel";
import { ThemeProvider, useTheme } from "@cogs/engine/widgets/theme";

import { sizes, theme } from "./theme";

interface ScreenProps extends Pick<UiBoxProps, "interactive" | "onClick" | "onConfirm" | "onCancel"> {
    /** Stretched over the window; without one the game under the screen is dimmed. */
    background?: cogs_native.TextureHandle;
    /** Starts at the top, not in the middle, eg so that what does not fit loses its end. Default false. */
    top?: boolean;
    children?: UiNode;
}

/**
 * Returns an element in the demo's theme, to mount.
 *
 * @param element - What to show.
 */
function themed(element: UiNode): UiNode {
    return <ThemeProvider theme={theme}>{element}</ThemeProvider>;
}

/**
 * Centres what is inside over the whole window.
 *
 * @param props - What is behind, what is inside and the events the screen takes.
 */
function Screen(props: ScreenProps): UiNode {
    const { background, top = false, children, ...handlers } = props;
    const { colors, spacing } = useTheme();
    return (
        <>
            {background === undefined ? (
                <box edgeToEdge width="100%" height="100%" fill={colors.scrim} />
            ) : (
                <image edgeToEdge width="100%" height="100%" texture={background} />
            )}
            <box width="100%" height="100%" padding={spacing.medium} gap={spacing.medium} alignX="centre" alignY={top ? "top" : "middle"} {...handlers}>
                {children}
            </box>
        </>
    );
}

/**
 * A titled panel, what is inside centred under the title.
 *
 * @param props - The title and what is inside.
 */
function MenuPanel(props: { title: string; children?: UiNode }): UiNode {
    return (
        <Panel width="grow" maxWidth={sizes.menu} padding="large" gap="medium" alignX="centre">
            <Label variant="title" textAlign="centre">{props.title}</Label>
            {props.children}
        </Panel>
    );
}

export { MenuPanel, Screen, themed };
