// Keeps debug code out of what a release build bundles: only files in a debug/ folder may import from
// one. A bundle holds what its entry imports, so an import from anywhere else would ship. Within a
// game's src/debug/, displays.ts and displays/ are in optimised builds too, so of all debug code they
// may import only each other and the engine's display-tier modules.

import { posix } from "node:path";

const debugImports = {
    regex: "^(\\.\\.?|@cogs/engine)/(.*/)?debug(/|$)",
    message: "Only code in a debug/ folder may import debug code: it would end up in release " +
        "builds. Import this from src/debug/main.ts instead.",
};

// ESLint replaces a rule's options when a later config sets the rule for the same file, so a config
// that restricts imports further must repeat debugImports
const debugBoundaryConfig = {
    name: "cogs/debug-boundary",
    files: ["**/*.ts", "**/*.tsx"],
    ignores: ["**/debug/**"],
    rules: { "no-restricted-imports": ["error", { patterns: [debugImports] }] },
};

const DISPLAY_FILE = /^(.*\/src\/debug)\/displays(\.tsx?$|\/)/;
const DISPLAY_TIER_MODULE = /^@cogs\/engine\/debug\/(commands|imgui|displays(\/.+)?)$/;

/**
 * Returns whether a display file may import a module.
 *
 * @param file - The importing file, with forward slashes.
 * @param debugFolder - The game's src/debug.
 * @param module - The module as the import names it.
 */
function mayDisplayImport(file, debugFolder, module) {
    if (/^@cogs\/engine\/debug(\/|$)/.test(module)) {
        return DISPLAY_TIER_MODULE.test(module);
    }
    if (!module.startsWith(".")) {
        return true;
    }
    const imported = posix.join(posix.dirname(file), module);
    return /^displays(\/|$)/.test(posix.relative(debugFolder, imported)) || !/\/debug(\/|$)/.test(imported);
}

const displayImports = {
    meta: {
        type: "problem",
        docs: { description: "Keep the debug tools out of src/debug/displays.ts and src/debug/displays/" },
        schema: [],
        messages: {
            tool: "Displays are in optimised builds, which have no debug tools: of debug code they " +
                "may import only @cogs/engine/debug/commands, /imgui, /displays and /displays/*, and " +
                "each other. Import '{{module}}' from src/debug/main.ts instead.",
        },
    },
    create(context) {
        const file = context.filename.replaceAll("\\", "/");
        const debugFolder = DISPLAY_FILE.exec(file)?.[1];
        if (debugFolder === undefined) {
            return {};
        }
        const check = ({ source }) => {
            const module = source?.value;
            if (typeof module === "string" && !mayDisplayImport(file, debugFolder, module)) {
                context.report({ node: source, messageId: "tool", data: { module } });
            }
        };
        return {
            ImportDeclaration: check,
            ImportExpression: check,
            ExportAllDeclaration: check,
            ExportNamedDeclaration: check,
        };
    },
};

const debugDisplaysConfig = {
    name: "cogs/debug-displays",
    files: ["**/src/debug/displays.ts", "**/src/debug/displays/**/*.{ts,tsx}"],
    // the engine's own are what games import, and no bundle holds a test
    ignores: ["packages/engine/**", "**/*.test.{ts,tsx}"],
    plugins: { "cogs-debug": { rules: { "display-imports": displayImports } } },
    rules: { "cogs-debug/display-imports": "error" },
};

export { debugBoundaryConfig, debugDisplaysConfig, debugImports };
