// Lints every script project in the repository as a game's scripts are (tools/eslint/game.mjs).

import { defineConfig } from "eslint/config";

import gameConfig from "./tools/eslint/game.mjs";

export default defineConfig(
    {
        // tests/consumer/ has its own config, which works only in the copy consumer_check.py makes
        ignores: ["out/", "**/out/", "third_party/", "tools/eslint/tests/fixture/", "tests/consumer/"],
    },
    gameConfig,
    {
        name: "cogs/repository",
        files: ["**/*.ts", "**/*.tsx"],
        languageOptions: {
            parserOptions: { tsconfigRootDir: import.meta.dirname },
        },
    },
);
