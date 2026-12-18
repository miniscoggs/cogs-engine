// Lints every script project; src/rules/ and src/bots/ also get the safe subset
// (tools/eslint/safe-subset.mjs).

import { defineConfig } from "eslint/config";
import tseslint from "typescript-eslint";

import { safeSubsetConfig } from "./tools/eslint/safe-subset.mjs";

export default defineConfig(
    {
        ignores: ["build/", "out/", "**/out/", ".cache/", "third_party/", "tools/eslint/tests/fixture/"],
    },
    {
        name: "cogs/scripts",
        files: ["**/*.ts"],
        extends: [tseslint.configs.recommendedTypeChecked],
        languageOptions: {
            parserOptions: { projectService: true, tsconfigRootDir: import.meta.dirname },
        },
    },
    safeSubsetConfig,
);
