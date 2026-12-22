import { h } from "../ui";
import type { UiImageProps, UiNode } from "../ui";
import { useTheme } from "./theme";
import type { ThemeColor } from "./theme";

/** The props of {@link Image}: an `<image>`'s, which cannot go without a texture or a size. */
interface ImageProps extends Omit<UiImageProps, "texture" | "tint" | "width" | "height"> {
    texture: cogs_native.TextureHandle;
    /** The picture is stretched to fill this. */
    width: NonNullable<UiImageProps["width"]>;
    height: NonNullable<UiImageProps["height"]>;
    /** Multiplies the picture's own colours, eg to colour a white icon. Default none. */
    tint?: ThemeColor;
}

/**
 * Shows a picture.
 *
 * @param props - The texture, its size and its tint.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Image } from "@cogs/engine/widgets/image";
 *
 * const icon = <Image texture={ctx.assets.pause} width={24} height={24} tint="textMuted" />;
 * ```
 */
function Image(props: ImageProps): UiNode {
    const { tint, ...rest } = props;
    const { colors } = useTheme();
    return <image {...rest} tint={tint === undefined ? undefined : colors[tint]} />;
}

export { Image };
export type { ImageProps };
