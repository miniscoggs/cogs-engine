import { h, useDraggable, useRef } from "../ui";
import type { UiBoxProps, UiNode, UiPointerEvent } from "../ui";
import type { ViewNode } from "../view";
import { FOCUS_RING, MIN_TARGET, useWidgetFocus } from "./shared";
import { useTheme } from "./theme";

const THUMB = 24; // dp
const RAIL = 6; // dp
const STEP_SLACK = 0.001; // of a step: a value this near one is on it

/** The props of {@link Slider}. */
interface SliderProps extends Pick<UiBoxProps, "width" | "minWidth" | "maxWidth" | "anchor" | "pivot" | "offset"> {
    value: number;
    min: number;
    max: number;
    /** Above 0: the values are `min` plus a whole number of these, and `max`. */
    step: number;
    /** The player moved it, eg to preview a volume. */
    onChange: (this: void, value: number) => void;
    /** The player let go, or changed it with a key: the value to keep. */
    onCommit?: (this: void, value: number) => void;
    /** Greyed out: takes presses but does nothing, and cannot be focused. Default false. */
    disabled?: boolean;
    /** Takes the focus when its scene or modal opens. Default false. */
    autoFocus?: boolean;
}

/**
 * A thumb on a rail that picks a number: pressed or dragged by a pointer, or moved a step by left
 * and right while focused. It is as wide as the space it has unless given a width.
 *
 * @param props - Its range and value, and what moving it does.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Slider } from "@cogs/engine/widgets/slider";
 *
 * const volume = <Slider value={level} min={0} max={1} step={0.1} onChange={setLevel} onCommit={save} />;
 * ```
 */
function Slider(props: SliderProps): UiNode {
    const { value, min, max, step, onChange, onCommit, disabled = false, autoFocus, width = "grow", ...layout } = props;
    const { colors, play, radius, spacing } = useTheme();
    const track = useRef<ViewNode>();
    const pointer = useRef<number>();
    const latest = useRef(value); // ahead of the props until they are rendered
    latest.current = value;

    const change = (wanted: number): boolean => {
        const next = Math.max(min, Math.min(max, wanted));
        if (next === latest.current) {
            return false;
        }
        latest.current = next;
        onChange(next);
        return true;
    };
    const commit = (): void => {
        play("press");
        onCommit?.(latest.current);
    };
    const follow = (event: UiPointerEvent): void => {
        const node = track.current;
        const size = node?.size;
        if (event.id !== pointer.current || node === undefined || size === undefined || size.x <= THUMB) {
            return;
        }
        const ratio = (event.x - node.worldPosition.x - THUMB / 2) / (size.x - THUMB);
        // the far end is `max` even when no whole number of steps reaches it
        change(ratio >= 1 ? max : min + Math.floor((ratio * (max - min)) / step + 0.5) * step);
    };
    const drag = useDraggable({ disabled, onDragStart: follow, onDrag: follow });
    const focus = useWidgetFocus({ autoFocus, disabled });

    const percent = max > min ? Math.max(0, Math.min(100, ((value - min) / (max - min)) * 100)) : 0;
    const thumb = disabled ? "onDisabled" : drag.dragging ? "primaryHover" : "primary";
    return (
        <box
            minWidth={MIN_TARGET}
            {...layout}
            width={width}
            height={MIN_TARGET}
            direction="row"
            padding={{ left: spacing.small, right: spacing.small }}
            alignY="middle"
            radius={radius.medium}
            border={focus.focusVisible ? FOCUS_RING : 0}
            borderColor={colors.focusRing}
            {...drag.props}
            {...focus.props}
            onPress={(event) => {
                if (!disabled && pointer.current === undefined) {
                    pointer.current = event.id;
                    follow(event);
                }
                return true;
            }}
            onRelease={(event) => {
                if (pointer.current === event.id) {
                    pointer.current = undefined;
                    if (!disabled) {
                        commit();
                    }
                }
                return true;
            }}
            onNav={(event) => {
                if (disabled || (event.direction !== "left" && event.direction !== "right")) {
                    return false;
                }
                // to the step beside the value, which is between two at a `max` no step reaches
                const steps = (latest.current - min) / step;
                const beside = event.direction === "left" ? Math.ceil(steps - 1 - STEP_SLACK) : Math.floor(steps + 1 + STEP_SLACK);
                if (change(min + beside * step)) {
                    commit();
                }
                return true;
            }}
        >
            {/* the padding is the thumb's room: the two parts of the rail share what is left */}
            <box ref={track} width="grow" height={THUMB} direction="row" padding={{ right: THUMB }} alignY="middle">
                <box width={`${percent}%`} height={RAIL} fill={colors[disabled ? "onDisabled" : "primary"]} />
                <box width={THUMB} height={THUMB} fill={colors[thumb]} radius={THUMB / 2} />
                <box width={`${100 - percent}%`} height={RAIL} fill={colors[disabled ? "disabled" : "surfaceBorder"]} />
            </box>
        </box>
    );
}

export { Slider };
export type { SliderProps };
