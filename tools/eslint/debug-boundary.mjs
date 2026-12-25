// Keeps debug code out of what a release build bundles: only files in a debug/ folder may import from
// one. A bundle holds what its entry imports, so an import from anywhere else would ship.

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

export { debugBoundaryConfig, debugImports };
