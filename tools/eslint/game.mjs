// The lint of a game's scripts, which a game's eslint.config.mjs re-exports: only debug/ folders may
// import debug code (debug-boundary.mjs), and src/rules/ and src/bots/ also get the safe subset
// (safe-subset.mjs), which bans imports from src/view/ and, except in their *.test.ts files, of the
// engine beyond its rules.

import { defineConfig } from "eslint/config";
import tseslint from "typescript-eslint";

import { debugBoundaryConfig } from "./debug-boundary.mjs";
import { safeSubsetConfig, safeSubsetTestConfig } from "./safe-subset.mjs";

export default defineConfig(
    {
        ignores: [".cache/", ".cogs/", "build/"],
    },
    {
        name: "cogs/scripts",
        files: ["**/*.ts", "**/*.tsx"],
        extends: [tseslint.configs.recommendedTypeChecked],
        languageOptions: {
            parserOptions: { projectService: true },
        },
    },
    debugBoundaryConfig,
    safeSubsetConfig,
    safeSubsetTestConfig,
);
