// Tests that the repository's ESLint config lets only debug/ folders import debug code
// (tools/eslint/debug-boundary.mjs), in a game and in the engine, and a game's displays import no
// debug tools.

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
    ruleFilter: ({ ruleId }) => ["no-restricted-imports", "cogs-debug/display-imports"].includes(ruleId),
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

describe("the imports of a game's displays", () => {
    const entry = "apps/demo/src/debug/displays.ts";
    const display = "apps/demo/src/debug/displays/cogs.ts";
    const deepDisplay = "apps/demo/src/debug/displays/round/cogs.ts";
    const displayModules = ["@cogs/engine", "@cogs/engine/app/hooks", "@cogs/engine/debug/commands",
        "@cogs/engine/debug/imgui", "@cogs/engine/debug/displays", "@cogs/engine/debug/displays/state"];
    const toolModules = ["@cogs/engine/debug/actions", "@cogs/engine/debug/tools/edit",
        "@cogs/engine/debug/dev/auto_report", "@cogs/engine/debug"];

    it("fail for the engine's debug tools", async () => {
        for (const file of [entry, display, deepDisplay]) {
            for (const module of toolModules) {
                const errors = await importErrors(file, module);
                assert.ok(errors.some((message) => message.includes("have no debug tools")),
                    `${module} passed in ${file}`);
            }
        }
    });

    it("fail for the rest of the debug folder", async () => {
        const imports = [[entry, "./actions"], [entry, "./main"], [entry, "./displays_tools"],
            [display, "../actions"], [display, "../tools/spawn"], [display, ".."],
            [deepDisplay, "../../actions"]];
        for (const [file, module] of imports) {
            assert.equal((await importErrors(file, module)).length, 1, `${module} passed in ${file}`);
        }
    });

    it("pass for display modules, each other and the game", async () => {
        const imports = [...displayModules.map((module) => [display, module]),
            [entry, "./displays/cogs"], [entry, "../rules/cog_catcher"], [display, "./session"],
            [display, "../displays"], [display, "../../rules/cog_catcher"], [deepDisplay, "../session"],
            [deepDisplay, "../../../rules/cog_catcher"]];
        for (const [file, module] of imports) {
            assert.deepEqual(await importErrors(file, module), [], `${module} failed in ${file}`);
        }
    });

    it("are not held to it in the debug entry, a test or the engine", async () => {
        for (const file of ["apps/demo/src/debug/main.ts", "apps/demo/src/debug/displays/cogs.test.ts",
            "packages/engine/src/debug/displays/state.ts"]) {
            assert.deepEqual(await importErrors(file, "@cogs/engine/debug/tools/edit"), [], file);
        }
    });

    it("are checked in a re-export too", async () => {
        const [result] = await eslint.lintText('export * from "../actions";\n',
            { filePath: join(repoRoot, display) });
        assert.equal(result.messages.length, 1);
    });
});
