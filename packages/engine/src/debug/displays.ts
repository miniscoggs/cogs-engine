// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

// Debug windows written in TypeScript. A game's debug entry imports the files that define its own
// before the game's entry; nothing else may, so a build without the debug host has none of them.

import requireLibrary from "./require_library";

requireLibrary("displays", "script", "display_define");

interface DisplayDefinition {
    /** What `show` and `hide` call it: one word that no other display has. */
    name: string;
    /** What its title bar says. */
    title: string;
    /** How large it first opens, in window points, if there is room; 420 by 300 by default. */
    size?: { readonly width: number; readonly height: number };
    /**
     * Fills the window with calls from `@cogs/engine/debug/imgui`, each frame it is shown. What it
     * throws is reported as a script error and hides the display, and the game carries on.
     */
    draw: (this: void) => void;
}

/**
 * Adds a display to the debug host, hidden until `show <name>`. Call it while the bundle loads, from
 * a file the game's debug entry imports.
 *
 * @param definition - The display.
 *
 * @example
 * ```ts
 * import { defineDisplay } from "@cogs/engine/debug/displays";
 * import { button, text } from "@cogs/engine/debug/imgui";
 *
 * defineDisplay({
 *     name: "score",
 *     title: "Score",
 *     draw: () => {
 *         text(`score ${session.app?.state.score ?? 0}`);
 *         if (button("Reset")) {
 *             session.app?.dispatch({ type: "restart" });
 *         }
 *     },
 * });
 * ```
 */
function defineDisplay(definition: DisplayDefinition): void {
    const { name, title, size, draw } = definition;
    cogs_native.display_define(name, title, size?.width, size?.height, draw);
}

export { defineDisplay };
export type { DisplayDefinition };
