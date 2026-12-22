// The theme: the colours, sizes, motion and sounds widgets draw with, as tokens named by role. A
// widget never holds a raw value, so a game restyles every one by giving its own theme.

import { assets, audio } from "../app/services";
import { createContext, h, useContext, useMemo } from "../ui";
import type { UiNode } from "../ui";
import type { ViewColor } from "../view";

/** What a colour is for. An `on` colour is for what sits on the one it names. */
type ThemeColor =
    | "surface"
    | "surfaceBorder"
    | "text"
    | "textMuted"
    | "primary"
    | "primaryHover"
    | "primaryPressed"
    | "onPrimary"
    | "disabled"
    | "onDisabled"
    | "focusRing"
    | "scrim";

/** The type scale. */
type ThemeTextVariant = "caption" | "body" | "heading" | "title";

/** A step of the spacing or radius scale. */
type ThemeStep = "small" | "medium" | "large";

/** A sound by path, without extension; volume 1 plays it as decoded, the default. */
interface ThemeSound {
    path: string;
    volume?: number;
}

/** When widgets make a sound: activated, or focused by keys or a controller. */
type ThemeSoundName = "press" | "focus";

/** Every token, as {@link defineTheme} returns them. */
interface Theme {
    /** The MSDF font's path within the assets folder, without extension. */
    font: string;
    colors: Record<ThemeColor, ViewColor>;
    /** Em sizes in dp. */
    text: Record<ThemeTextVariant, number>;
    /** Whole dp. */
    spacing: Record<ThemeStep, number>;
    /** Corner radii in dp. */
    radius: Record<ThemeStep, number>;
    /** Seconds: `fast` for feedback under a finger, `normal` for what comes and goes. */
    motion: Record<"fast" | "normal", number>;
    /** False plays nothing. */
    sounds: Record<ThemeSoundName, ThemeSound | false>;
}

/** What a game changes of the default theme, token by token. */
type ThemeOverrides = { [Group in keyof Theme]?: Theme[Group] extends string ? Theme[Group] : Partial<Theme[Group]> };

/** The theme as widgets use it, with its assets loaded. */
interface ThemeInUse extends Theme {
    fontHandle: cogs_native.FontHandle;
    /** Plays one of the theme's sounds, if it has it. */
    play: (this: void, name: ThemeSoundName) => void;
}

/**
 * Returns a colour from its hex digits.
 *
 * @param rgb - Eg 0xff8000 for orange.
 * @param alpha - 0 to 1.
 */
function hex(rgb: number, alpha = 1): ViewColor {
    return { r: ((rgb >>> 16) & 0xff) / 255, g: ((rgb >>> 8) & 0xff) / 255, b: (rgb & 0xff) / 255, a: alpha };
}

/** Light text on dusky blue with brass buttons. Needs the assets `fonts/inter` and `audio/click`. */
const defaultTheme: Theme = {
    font: "fonts/inter",
    colors: {
        surface: hex(0x212738),
        surfaceBorder: hex(0x465069),
        text: hex(0xeef0f6),
        textMuted: hex(0xa9b2c8),
        primary: hex(0xd6a03a),
        primaryHover: hex(0xe8b85a),
        primaryPressed: hex(0xb2812a),
        onPrimary: hex(0x1d1608),
        disabled: hex(0x363d50),
        onDisabled: hex(0x8d96ab),
        focusRing: hex(0xffffff),
        scrim: hex(0x05070c, 0.7),
    },
    text: { caption: 13, body: 16, heading: 21, title: 32 },
    spacing: { small: 8, medium: 16, large: 24 },
    radius: { small: 6, medium: 10, large: 16 },
    motion: { fast: 0.08, normal: 0.16 },
    sounds: { press: { path: "audio/click", volume: 0.6 }, focus: { path: "audio/click", volume: 0.2 } },
};

/**
 * Makes a theme from the default one, with some tokens changed.
 *
 * @param overrides - The tokens to change; the rest keep their defaults.
 * @returns The theme, for {@link ThemeProvider}.
 *
 * @example
 * ```ts
 * import { defineTheme } from "@cogs/engine/widgets/theme";
 *
 * export const castle = defineTheme({
 *     font: "fonts/castle",
 *     colors: { primary: { r: 0.6, g: 0.2, b: 0.2, a: 1 } },
 *     sounds: { focus: false },
 * });
 * ```
 */
function defineTheme(overrides: ThemeOverrides): Theme {
    return {
        font: overrides.font ?? defaultTheme.font,
        colors: { ...defaultTheme.colors, ...overrides.colors },
        text: { ...defaultTheme.text, ...overrides.text },
        spacing: { ...defaultTheme.spacing, ...overrides.spacing },
        radius: { ...defaultTheme.radius, ...overrides.radius },
        motion: { ...defaultTheme.motion, ...overrides.motion },
        sounds: { ...defaultTheme.sounds, ...overrides.sounds },
    };
}

/**
 * Loads a theme's font and sounds, which then stay loaded for the whole run.
 *
 * @param theme - The theme.
 */
function loadTheme(theme: Theme): ThemeInUse {
    const { press, focus } = theme.sounds;
    const handles = {
        press: press === false ? undefined : assets.loadSound(press.path),
        focus: focus === false ? undefined : assets.loadSound(focus.path),
    };
    return {
        ...theme,
        fontHandle: assets.loadFont(theme.font),
        play: (name) => {
            const sound = theme.sounds[name];
            const handle = handles[name];
            if (sound !== false && handle !== undefined) {
                audio.play(handle, sound.volume);
            }
        },
    };
}

const ThemeContext = createContext<ThemeInUse | undefined>(undefined);

/** The props of {@link ThemeProvider}. */
interface ThemeProviderProps {
    /** Changing it restyles everything inside. */
    theme: Theme;
    children?: UiNode;
}

/**
 * Gives the widgets inside a theme; without one they use the default.
 *
 * @param props - The theme and what it is for.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { ThemeProvider } from "@cogs/engine/widgets/theme";
 *
 * ctx.mount(<ThemeProvider theme={castle}><Menu /></ThemeProvider>);
 * ```
 */
function ThemeProvider(props: ThemeProviderProps): UiNode {
    const { theme } = props;
    const loaded = useMemo(() => loadTheme(theme), [theme]);
    return <ThemeContext.Provider value={loaded}>{props.children}</ThemeContext.Provider>;
}

/**
 * Returns the theme of the nearest {@link ThemeProvider}, or the default, for a component to take
 * its tokens from.
 *
 * @returns The tokens, the font to give `<text>` and a way to play the theme's sounds.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { useTheme } from "@cogs/engine/widgets/theme";
 *
 * function Divider() {
 *     const { colors } = useTheme();
 *     return <box width="grow" height={1} fill={colors.surfaceBorder} />;
 * }
 * ```
 */
function useTheme(): ThemeInUse {
    const provided = useContext(ThemeContext);
    return useMemo(() => provided ?? loadTheme(defaultTheme), [provided]);
}

export { defaultTheme, defineTheme, ThemeProvider, useTheme };
export type {
    Theme,
    ThemeColor,
    ThemeInUse,
    ThemeOverrides,
    ThemeProviderProps,
    ThemeSound,
    ThemeSoundName,
    ThemeStep,
    ThemeTextVariant,
};
