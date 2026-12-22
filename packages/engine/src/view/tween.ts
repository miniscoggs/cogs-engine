// Tweens: node properties animated on unscaled real time by the engine, and timers. The engine
// reports finished tweens in the frame batch; finishTweens runs their callbacks.

import { guarded } from "../errors/guarded";

/** How a tween's progress is shaped over its duration. */
type ViewEasing = cogs_native.Easing;

/** When and how a tween runs. */
interface ViewTweenOptions {
    /** Seconds from start to target; 0 jumps there once the delay is over. */
    duration: number;
    /** Seconds before it starts, from wherever the property has got to by then. Default 0. */
    delay?: number;
    /** Default "linear". */
    easing?: ViewEasing;
}

/** A colour with straight alpha, each channel 0 to 1. */
interface ViewColor {
    r: number;
    g: number;
    b: number;
    a: number;
}

/** What a node tween animates towards: exactly one property. */
type ViewTweenTarget =
    | { position: { x: number; y: number } }
    | { scale: { x: number; y: number } }
    | { rotation: number }
    | { opacity: number }
    | { tint: ViewColor };

const finishCallbacks = new Map<cogs_native.TweenHandle, () => void>();
const MIN_PRUNE_SIZE = 64;
/** A tween cancelled by its node's destruction never reports; past this many callbacks, those are dropped. */
let pruneAt = MIN_PRUNE_SIZE;

/** A running tween or timer, as {@link ViewNode.tween} and {@link wait} return it. */
class ViewTween {
    readonly handle: cogs_native.TweenHandle;

    /**
     * Wraps a tween handle from the engine.
     *
     * @param handle - The handle.
     */
    constructor(handle: cogs_native.TweenHandle) {
        this.handle = handle;
    }

    /** Whether it is running or waiting out its delay, with its node alive. */
    get active(): boolean {
        return cogs_native.tween_active(this.handle);
    }

    /**
     * Calls fn once the tween finishes; never when it is cancelled or its node destroyed. A later
     * call replaces the callback.
     *
     * @param fn - Called with no arguments, protected: an error is logged and counted.
     * @returns This tween.
     */
    onFinish(fn: () => void): this {
        if (this.handle !== 0) {
            finishCallbacks.set(this.handle, fn);
        }
        return this;
    }

    /** Stops it where it is, without calling its finish callback. */
    cancel(): void {
        cogs_native.tween_cancel(this.handle);
        finishCallbacks.delete(this.handle);
    }
}

/**
 * Starts a tween on a node handle.
 *
 * @param node - The node.
 * @param target - The property and its target value.
 * @param options - Duration, delay and easing.
 */
function startTween(node: cogs_native.NodeHandle, target: ViewTweenTarget, options: ViewTweenOptions): ViewTween {
    const delay = options.delay ?? 0;
    const easing = options.easing ?? "linear";
    let handle: cogs_native.TweenHandle;
    if ("position" in target) {
        const { x, y } = target.position;
        handle = cogs_native.tween_to(node, "position", x, y, 0, 0, options.duration, delay, easing);
    } else if ("scale" in target) {
        const { x, y } = target.scale;
        handle = cogs_native.tween_to(node, "scale", x, y, 0, 0, options.duration, delay, easing);
    } else if ("rotation" in target) {
        handle = cogs_native.tween_to(node, "rotation", target.rotation, 0, 0, 0, options.duration, delay, easing);
    } else if ("opacity" in target) {
        handle = cogs_native.tween_to(node, "opacity", target.opacity, 0, 0, 0, options.duration, delay, easing);
    } else {
        const { r, g, b, a } = target.tint;
        handle = cogs_native.tween_to(node, "tint", r, g, b, a, options.duration, delay, easing);
    }
    return new ViewTween(handle);
}

/**
 * Starts a timer: a tween with no node that finishes after a number of real seconds.
 *
 * @param seconds - How long to wait.
 * @returns The timer; give it a callback with {@link ViewTween.onFinish}.
 *
 * @example
 * ```ts
 * import { wait } from "@cogs/engine";
 *
 * wait(0.5).onFinish(() => banner.destroy());
 * ```
 */
function wait(seconds: number): ViewTween {
    return new ViewTween(cogs_native.tween_timer(seconds));
}

/**
 * Runs the finish callbacks of the tweens the engine reported this frame, each protected.
 *
 * @param batch - The frame batch.
 */
function finishTweens(batch: cogs_native.FrameBatch): void {
    for (let index = 0; index < batch.finishedCount; index++) {
        const handle = batch.finished[index];
        if (handle === undefined) {
            continue;
        }
        const callback = finishCallbacks.get(handle);
        if (callback !== undefined) {
            finishCallbacks.delete(handle);
            guarded("tween finished", callback);
        }
    }
    if (finishCallbacks.size > pruneAt) {
        for (const handle of [...finishCallbacks.keys()]) {
            if (!cogs_native.tween_active(handle)) {
                finishCallbacks.delete(handle);
            }
        }
        pruneAt = Math.max(MIN_PRUNE_SIZE, finishCallbacks.size * 2);
    }
}

export { finishTweens, startTween, ViewTween, wait };
export type { ViewColor, ViewEasing, ViewTweenOptions, ViewTweenTarget };
