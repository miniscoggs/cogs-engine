import { h } from "../ui";
import type { UiNode, UiTextProps } from "../ui";
import { useTheme } from "./theme";
import type { ThemeColor, ThemeTextVariant } from "./theme";

/** The props of {@link Label}: a `<text>`'s, with its look taken from the theme. */
interface LabelProps extends Omit<UiTextProps, "font" | "size" | "color"> {
    /** Its size in the type scale. Default "body". */
    variant?: ThemeTextVariant;
    /** Default "text". */
    color?: ThemeColor;
}

/**
 * Shows words in the theme's font. They wrap between words where they do not fit.
 *
 * @param props - The words, as `value` or children, and how they look.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Label } from "@cogs/engine/widgets/label";
 *
 * const title = <Label variant="title" textAlign="centre">Castle</Label>;
 * ```
 */
function Label(props: LabelProps): UiNode {
    const { variant = "body", color = "text", ...rest } = props;
    const theme = useTheme();
    return <text {...rest} font={theme.fontHandle} size={theme.text[variant]} color={theme.colors[color]} />;
}

export { Label };
export type { LabelProps };
