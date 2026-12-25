// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

/** The debug libraries that debug modules call, by their names in DEBUG lists, and their CMake targets. */
const LIBRARY_TARGETS = { script: "cogs_debug_script", tools: "cogs_debug_tools", dev: "cogs_dev" };

/**
 * Throws, naming the library to add, when the app was built without one that a module needs.
 *
 * @param module - The module of @cogs/engine/debug that needs it.
 * @param library - The library.
 * @param native - One of the library's natives.
 */
function requireLibrary(module: string, library: keyof typeof LIBRARY_TARGETS, native: keyof typeof cogs_native): void {
    // a build without the library has none of its natives, whatever the typings say
    if ((cogs_native as Partial<typeof cogs_native>)[native] === undefined) {
        throw new Error(
            `@cogs/engine/debug/${module} needs the debug library \`${library}\` (${LIBRARY_TARGETS[library]}): add it to ` +
                "the DEBUG list of the app's cogs_add_scripted_app",
        );
    }
}

export default requireLibrary;
