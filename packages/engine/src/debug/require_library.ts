// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

/**
 * Throws, naming the library to add, when the app was built without the script bridge.
 *
 * @param module - The module of @cogs/engine/debug that needs it.
 * @param native - One of the natives it needs.
 */
function requireScriptLibrary(module: string, native: keyof typeof cogs_native): void {
    // a build without the library has none of its natives, whatever the typings say
    if ((cogs_native as Partial<typeof cogs_native>)[native] === undefined) {
        throw new Error(
            `@cogs/engine/debug/${module} needs the debug library \`script\` (cogs_debug_script): add it to the DEBUG ` +
                "list of the app's cogs_add_scripted_app",
        );
    }
}

export default requireScriptLibrary;
