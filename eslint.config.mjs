// Lints every script project in the repository as a game's scripts are (tools/eslint/game.mjs).

import { defineConfig } from "eslint/config";

import gameConfig from "./tools/eslint/game.mjs";

export default defineConfig(
    {
        // tests/consumer/ and templates/ are linted only as part of the games made from them
        ignores: ["out/", "**/out/", "third_party/", "tools/eslint/tests/fixture/", "tests/consumer/",
            "templates/"],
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
