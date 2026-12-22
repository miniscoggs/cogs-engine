import { h, useEffect, useFocusable, usePressable, useRef } from "../ui";
import type { UiBoxProps, UiNode } from "../ui";
import type { ViewNode } from "../view";
import { Label } from "./label";
import { useTheme } from "./theme";
import type { ThemeColor } from "./theme";

const MIN_TARGET = 44; // dp a finger can hit
const PRESSED_SCALE = { x: 0.96, y: 0.96 };
const FULL_SCALE = { x: 1, y: 1 };
const FOCUS_RING = 3; // dp

/** The props of {@link Button}. */
interface ButtonProps extends Pick<UiBoxProps, "width" | "minWidth" | "maxWidth" | "anchor" | "pivot" | "offset"> {
    label: string;
    /** Clicked, or confirmed while focused. */
    onPress: (this: void) => void;
    /** Greyed out: takes presses but does nothing, and cannot be focused. Default false. */
    disabled?: boolean;
    /** Takes the focus when its scene or modal opens. Default false. */
    autoFocus?: boolean;
}

/**
 * A button with a text on it, for pointers, keys and controllers.
 *
 * @param props - Its text and what pressing it does.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Button } from "@cogs/engine/widgets/button";
 *
 * const play = <Button label={t("play")} onPress={() => startGame()} autoFocus />;
 * ```
 */
function Button(props: ButtonProps): UiNode {
    const { label, onPress, disabled = false, autoFocus, ...layout } = props;
    const { colors, motion, play, radius, spacing } = useTheme();
    const node = useRef<ViewNode>();
    const wasPressed = useRef(false);

    const scaleTo = (scale: typeof FULL_SCALE): void => {
        node.current?.tween({ scale }, { duration: motion.fast, easing: "quadOut" });
    };
    const press = usePressable({
        disabled,
        onClick: () => {
            play("press");
            if (node.current !== undefined) {
                node.current.scale = PRESSED_SCALE; // a confirm comes with no press before it
                scaleTo(FULL_SCALE);
            }
            onPress();
        },
    });
    const focus = useFocusable({ autoFocus, disabled });
    useEffect(() => {
        if (press.pressed !== wasPressed.current) {
            wasPressed.current = press.pressed;
            scaleTo(press.pressed ? PRESSED_SCALE : FULL_SCALE);
        }
    }, [press.pressed]);

    let fill: ThemeColor = "primary";
    if (disabled) {
        fill = "disabled";
    } else if (press.pressed) {
        fill = "primaryPressed";
    } else if (press.hovered) {
        fill = "primaryHover";
    }
    return (
        <box
            minWidth={MIN_TARGET}
            {...layout}
            ref={node}
            minHeight={MIN_TARGET}
            padding={{ left: spacing.medium, right: spacing.medium, top: spacing.small, bottom: spacing.small }}
            alignX="centre"
            alignY="middle"
            fill={colors[fill]}
            radius={radius.medium}
            border={focus.focusVisible ? FOCUS_RING : 0}
            borderColor={colors.focusRing}
            {...press.props}
            {...focus.props}
            onFocus={(event) => {
                if (cogs_native.ui_focus_visible()) {
                    play("focus");
                }
                return focus.props.onFocus?.(event);
            }}
        >
            <Label textAlign="centre" color={disabled ? "onDisabled" : "onPrimary"}>{label}</Label>
        </box>
    );
}

export { Button };
export type { ButtonProps };
