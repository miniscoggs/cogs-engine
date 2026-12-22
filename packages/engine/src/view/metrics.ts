// The window's measurements, and the player's UI scale, which changes how many pixels a dp covers.

/** The window as the screen root sees it. A dp covers displayScale x uiScale pixels. */
interface ViewMetrics {
    /** The screen root's size in dp. */
    width: number;
    height: number;
    /** The window's size in pixels. */
    pixelWidth: number;
    pixelHeight: number;
    /** The system's scale for the display, eg 1.5. */
    displayScale: number;
    /** The player's scale; see {@link setUiScale}. */
    uiScale: number;
    /** How far a notch or system bar reaches in from each edge, in dp. */
    safeLeft: number;
    safeTop: number;
    safeRight: number;
    safeBottom: number;
}

/**
 * Returns the window's measurements now. A resize event carries the same ones whenever any changes.
 *
 * @returns The measurements.
 *
 * @example
 * ```ts
 * import { createNode, viewMetrics } from "@cogs/engine";
 *
 * const { width, height } = viewMetrics();
 * const middle = createNode("screen", { position: { x: width / 2, y: height / 2 } });
 * ```
 */
function viewMetrics(): ViewMetrics {
    const [width, height, pixelWidth, pixelHeight, displayScale, uiScale, safeLeft, safeTop, safeRight, safeBottom] =
        cogs_native.view_metrics();
    return { width, height, pixelWidth, pixelHeight, displayScale, uiScale, safeLeft, safeTop, safeRight, safeBottom };
}

/**
 * Scales everything under the screen root. The next frame brings a resize event with the new
 * measurements.
 *
 * @param scale - Held to 0.75 to 1.5; 1 is the system's own size.
 *
 * @example
 * ```ts
 * import { setUiScale } from "@cogs/engine";
 *
 * setUiScale(1.25);
 * ```
 */
function setUiScale(scale: number): void {
    cogs_native.ui_set_scale(scale);
}

export { setUiScale, viewMetrics };
export type { ViewMetrics };
