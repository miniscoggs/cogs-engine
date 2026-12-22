import { h } from "../ui";
import type { UiBoxProps, UiNode } from "../ui";
import { useTheme } from "./theme";
import type { ThemeStep } from "./theme";

/** The props of {@link Panel}: a `<box>`'s, with its look and spacing taken from the theme. */
interface PanelProps extends Omit<UiBoxProps, "fill" | "radius" | "border" | "borderColor" | "padding" | "gap"> {
    /** Between the edges and what is inside. Default "medium". */
    padding?: ThemeStep;
    /** Between the things inside. Default "small". */
    gap?: ThemeStep;
}

/**
 * Holds other elements on the theme's surface, one below the other unless `direction` says "row".
 *
 * @param props - What is inside and how it is laid out.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Label } from "@cogs/engine/widgets/label";
 * import { Panel } from "@cogs/engine/widgets/panel";
 *
 * const lives = <Panel anchor="topLeft" padding="small"><Label>Lives 3</Label></Panel>;
 * ```
 */
function Panel(props: PanelProps): UiNode {
    const { padding = "medium", gap = "small", ...rest } = props;
    const { colors, radius, spacing } = useTheme();
    return (
        <box
            {...rest}
            padding={spacing[padding]}
            gap={spacing[gap]}
            fill={colors.surface}
            radius={radius.large}
            border={1}
            borderColor={colors.surfaceBorder}
        />
    );
}

export { Panel };
export type { PanelProps };
