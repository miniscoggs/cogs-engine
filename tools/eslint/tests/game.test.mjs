// Tests the config a game re-exports (tools/eslint/game.mjs) in a folder that is not the
// repository's root, where a game's src/ is at the top.

import assert from "node:assert/strict";
import { describe, it } from "node:test";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

import { ESLint } from "eslint";

const testsDir = dirname(fileURLToPath(import.meta.url));
const gameDir = join(testsDir, "fixture");
const eslint = new ESLint({
    cwd: gameDir,
    overrideConfigFile: join(testsDir, "..", "game.mjs"),
    // only the import rule matters, and the others would need every file to be in a project
    overrideConfig: { languageOptions: { parserOptions: { projectService: false } } },
    ruleFilter: ({ ruleId }) => ruleId === "no-restricted-imports",
});

/**
 * Returns the messages a game's config gives an import of a module from a file.
 *
 * @param file - The importing file, relative to the game. It need not exist.
 * @param module - The module imported, eg "../view/board".
 */
async function importErrors(file, module) {
    const [result] = await eslint.lintText(`import "${module}";\n`,
        { filePath: join(gameDir, file) });
    return result.messages.map((message) => message.message);
}

describe("a game's ESLint config", () => {
    it("fails view imports from the rules and bots, their tests included", async () => {
        for (const file of ["src/rules/move.ts", "src/rules/move.test.ts", "src/bots/greedy.ts",
            "src/bots/deep/greedy.test.ts"]) {
            const errors = await importErrors(file, "../view/board");
            assert.ok(errors.some((message) => message.includes("may not import from src/view")),
                `${file} passed`);
        }
    });

    it("passes them from the rest of the game", async () => {
        assert.deepEqual(await importErrors("src/control/menu.ts", "../view/board"), []);
    });

    it("fails debug imports outside debug/", async () => {
        const errors = await importErrors("src/main.ts", "./debug/spawn");
        assert.ok(errors.some((message) => message.includes("Only code in a debug/ folder")));
    });

    it("ignores the link to the engine and the build tree", async () => {
        for (const file of [".cogs/engine/packages/engine/src/index.ts", "build/generated.ts"]) {
            assert.ok(await eslint.isPathIgnored(join(gameDir, file)), `${file} is linted`);
        }
    });
});
