// A picture that keeps turning, on real time, so it runs while the clock is held.

import { useEffect, useRef } from "@cogs/engine/ui";
import type { UiRef } from "@cogs/engine/ui";
import type { ViewNode } from "@cogs/engine";

/**
 * Turns an element for as long as it is mounted.
 *
 * @param seconds - How long a turn takes.
 * @returns The ref for the element.
 */
function useSpin(seconds: number): UiRef<ViewNode | undefined> {
    const node = useRef<ViewNode>();
    useEffect(() => {
        const turn = (turns: number): void => {
            node.current?.tween({ rotation: turns * 2 * Math.PI }, { duration: seconds }).onFinish(() => turn(turns + 1));
        };
        turn(1);
    }, []);
    return node;
}

export default useSpin;
