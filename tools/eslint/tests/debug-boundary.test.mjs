// Tests that the repository's ESLint config lets only debug/ folders import debug code
// (tools/eslint/debug-boundary.mjs), in a game and in the engine.

import assert from "node:assert/strict";
import { describe, it } from "node:test";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

import { ESLint } from "eslint";

const repoRoot = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const eslint = new ESLint({
    cwd: repoRoot,
    // only the import rule matters, and the others would need every file to be in a project
    overrideConfig: { languageOptions: { parserOptions: { projectService: false } } },
    ruleFilter: ({ ruleId }) => ruleId === "no-restricted-imports",
});

/**
 * Returns the messages the repository's config gives an import of a module from a file.
 *
 * @param file - The importing file, relative to the repository. It need not exist.
 * @param module - The module imported, eg "../debug/commands".
 */
async function importErrors(file, module) {
    const [result] = await eslint.lintText(`import "${module}";\n`,
        { filePath: join(repoRoot, file) });
    return result.messages.map((message) => message.message);
}

const outsideFiles = [
    "apps/demo/src/view/hud.tsx",
    "apps/demo/src/main.ts",
    "apps/demo/src/rules/cog_catcher.ts",
    "apps/demo/src/rules/cog_catcher.test.ts",
    "apps/demo/src/bots/greedy.ts",
    "packages/engine/src/game/host.ts",
    "packages/engine/src/rules/rng.ts",
];
const debugFiles = ["apps/demo/src/debug/main.ts", "packages/engine/src/debug/displays/state.ts"];
const debugModules = [
    "@cogs/engine/debug/commands",
    "@cogs/engine/debug/displays/state",
    "../debug/spawn",
    "./debug/spawn",
    "../debug",
    "../../../engine/src/debug/commands",
];

describe("the debug import boundary", () => {
    for (const file of outsideFiles) {
        it(`fails debug imports from ${file}`, async () => {
            for (const module of debugModules) {
                const errors = await importErrors(file, module);
                assert.ok(errors.some((message) => message.includes("Only code in a debug/ folder")),
                    `${module} passed`);
            }
        });
    }

    for (const file of debugFiles) {
        it(`passes them from ${file}`, async () => {
            for (const module of debugModules) {
                assert.deepEqual(await importErrors(file, module), [], `${module} failed`);
            }
        });
    }

    it("passes modules that only have debug in their name", async () => {
        for (const module of ["./debugger", "../view/debug_text", "@cogs/engine/scenes"]) {
            assert.deepEqual(await importErrors("apps/demo/src/view/hud.tsx", module), []);
        }
    });
});
