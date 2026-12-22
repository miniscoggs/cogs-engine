import { useInputLabel } from "../app/input";
import { h } from "../ui";
import type { UiNode } from "../ui";
import { Label } from "./label";

/** The props of {@link Hint}. */
interface HintProps {
    /** One of the controls' actions, "ui.confirm" or "ui.cancel". */
    action: string;
    /** Returns the words around the action's label, eg with `t`. */
    text: (this: void, label: string) => string;
}

/**
 * A line telling the player what to press for an action, on the device used last. Nothing on touch,
 * or when the action has no binding there.
 *
 * @param props - The action and the words.
 *
 * @example
 * ```tsx
 * import { h } from "@cogs/engine/ui";
 * import { Hint } from "@cogs/engine/widgets/hint";
 *
 * // with pauseHint: "Press {button} to pause"
 * const hint = <Hint action="pause" text={(button) => t("pauseHint", { button })} />;
 * ```
 */
function Hint(props: HintProps): UiNode {
    const label = useInputLabel(props.action);
    return label === undefined ? undefined : <Label variant="caption" color="textMuted">{props.text(label)}</Label>;
}

export { Hint };
export type { HintProps };
