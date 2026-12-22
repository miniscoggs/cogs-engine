// What the widgets to be pressed or dragged share.

import { useFocusable } from "../ui";
import type { UiFocusable, UiFocusableOptions } from "../ui";
import { useTheme } from "./theme";

const MIN_TARGET = 44; // dp a finger can hit
const FOCUS_RING = 3; // dp

/**
 * useFocusable with the theme's focus sound, played for keys and controllers.
 *
 * @param options - Whether it asks for the focus, and whether it is disabled.
 */
function useWidgetFocus(options: UiFocusableOptions): UiFocusable {
    const { play } = useTheme();
    const focus = useFocusable(options);
    return {
        ...focus,
        props: {
            ...focus.props,
            onFocus: (event) => {
                if (cogs_native.ui_focus_visible()) {
                    play("focus");
                }
                return focus.props.onFocus?.(event);
            },
        },
    };
}

export { FOCUS_RING, MIN_TARGET, useWidgetFocus };
