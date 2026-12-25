// Lints every script project; only debug/ folders may import debug code
// (tools/eslint/debug-boundary.mjs), and src/rules/ and src/bots/ also get the safe subset
// (tools/eslint/safe-subset.mjs), with the engine import ban lifted for their *.test.ts files.

import { defineConfig } from "eslint/config";
import tseslint from "typescript-eslint";

import { debugBoundaryConfig } from "./tools/eslint/debug-boundary.mjs";
import { safeSubsetConfig, safeSubsetTestConfig } from "./tools/eslint/safe-subset.mjs";

export default defineConfig(
    {
        ignores: ["build/", "out/", "**/out/", ".cache/", "third_party/", "tools/eslint/tests/fixture/"],
    },
    {
        name: "cogs/scripts",
        files: ["**/*.ts", "**/*.tsx"],
        extends: [tseslint.configs.recommendedTypeChecked],
        languageOptions: {
            parserOptions: { projectService: true, tsconfigRootDir: import.meta.dirname },
        },
    },
    debugBoundaryConfig,
    safeSubsetConfig,
    safeSubsetTestConfig,
);
