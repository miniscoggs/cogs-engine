import { h, usePressable } from "../ui";
import type { UiBoxProps, UiNode } from "../ui";
import { Label } from "./label";
import { FOCUS_RING, MIN_TARGET, useWidgetFocus } from "./shared";
import { useTheme } from "./theme";
import type { ThemeColor } from "./theme";

const TRACK = { width: 52, height: 28 }; // dp
const KNOB = 22; // dp
const INSET = (TRACK.height - KNOB) / 2;

/** The props of {@link Toggle}. */
interface ToggleProps extends Pick<UiBoxProps, "width" | "minWidth" | "maxWidth" | "anchor" | "pivot" | "offset"> {
    label: string;
    value: boolean;
    /** Pressed, or confirmed while focused, with the other value. */
    onChange: (this: void, value: boolean) => void;
    /** Greyed out: takes presses but does nothing, and cannot be focused. Default false. */
    disabled?: boolean;
    /** Takes the focus when its scene or modal opens. Default false. */
    autoFocus?: boolean;
}

/**
 * A switch with a text beside it, for pointers, keys and controllers. It is as wide as the space it
 * has unless given a width.
 *
 * @param props - Its text, whether it is on and what flipping it does.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Toggle } from "@cogs/engine/widgets/toggle";
 *
 * const music = <Toggle label={t("music")} value={on} onChange={setOn} />;
 * ```
 */
function Toggle(props: ToggleProps): UiNode {
    const { label, value, onChange, disabled = false, autoFocus, width = "grow", ...layout } = props;
    const { colors, play, radius, spacing } = useTheme();
    const press = usePressable({
        disabled,
        onClick: () => {
            play("press");
            onChange(!value);
        },
    });
    const focus = useWidgetFocus({ autoFocus, disabled });

    let track: ThemeColor = value ? "primary" : "surfaceBorder";
    let knob: ThemeColor = value ? "onPrimary" : "textMuted";
    if (disabled) {
        track = "disabled";
        knob = "onDisabled";
    } else if (press.pressed) {
        track = value ? "primaryPressed" : track;
        knob = value ? knob : "text";
    } else if (press.hovered) {
        track = value ? "primaryHover" : track;
        knob = value ? knob : "text";
    }
    return (
        <box
            minWidth={MIN_TARGET}
            {...layout}
            width={width}
            minHeight={MIN_TARGET}
            direction="row"
            gap={spacing.medium}
            padding={{ left: spacing.small, right: spacing.small }}
            alignY="middle"
            radius={radius.medium}
            border={focus.focusVisible ? FOCUS_RING : 0}
            borderColor={colors.focusRing}
            {...press.props}
            {...focus.props}
        >
            <box width="grow">
                <Label color={disabled ? "onDisabled" : "text"}>{label}</Label>
            </box>
            <box
                width={TRACK.width}
                height={TRACK.height}
                direction="row"
                padding={INSET}
                alignX={value ? "right" : "left"}
                fill={colors[track]}
                radius={TRACK.height / 2}
            >
                <box width={KNOB} height={KNOB} fill={colors[knob]} radius={KNOB / 2} />
            </box>
        </box>
    );
}

export { Toggle };
export type { ToggleProps };
