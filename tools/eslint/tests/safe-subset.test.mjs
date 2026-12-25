// Tests the rules safe subset's lint (tools/eslint/): each built-in rule as the subset configures
// it, and each local rule, with ESLint's RuleTester; then that the repository's own config gives
// the subset to the files it should.

import assert from "node:assert/strict";
import { after, describe, it } from "node:test";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

import { ESLint, RuleTester } from "eslint";
import { builtinRules } from "eslint/use-at-your-own-risk";
import tseslint from "typescript-eslint";

import { debugImports } from "../debug-boundary.mjs";
import plugin from "../plugin.mjs";
import { safeSubsetRules, safeSubsetTestRules } from "../safe-subset.mjs";

RuleTester.describe = describe;
RuleTester.it = it;
RuleTester.itOnly = it.only;
RuleTester.afterAll = after;

const testsDir = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(testsDir, "..", "..", "..");
const fixtureDir = join(testsDir, "fixture");
const typedTester = new RuleTester({
    languageOptions: {
        parser: tseslint.parser,
        // with CI=true set the parser otherwise assumes a single run and types the fixture file
        // as it is on disk, not the code of each case, so the type-aware rules see no types
        parserOptions: {
            project: "./tsconfig.json",
            tsconfigRootDir: fixtureDir,
            disallowAutomaticSingleRunInference: true,
        },
    },
});
const typedFile = join(fixtureDir, "file.ts");

/**
 * Runs a built-in rule with the options the safe subset gives it.
 *
 * @param name - The rule name, eg "no-restricted-syntax".
 * @param cases - RuleTester's valid and invalid cases, without options.
 * @param rules - The rule settings to take the options from; the subset's by default.
 * @param label - The name the run is reported under; the rule name by default.
 */
function runBuiltin(name, cases, rules = safeSubsetRules, label = name) {
    const options = rules[name].slice(1);
    const withOptions = (testCase) => ({ ...testCase, options, filename: typedFile });
    typedTester.run(label, builtinRules.get(name), {
        valid: cases.valid.map((code) => withOptions({ code })),
        invalid: cases.invalid.map(withOptions),
    });
}

/**
 * Runs one of the local rules in tools/eslint/plugin.mjs.
 *
 * @param name - The rule name without its plugin prefix, eg "no-bare-division".
 * @param cases - RuleTester's valid and invalid cases.
 */
function runLocal(name, cases) {
    const inFile = (testCase) => ({ ...testCase, filename: typedFile });
    typedTester.run(name, plugin.rules[name], {
        valid: cases.valid.map((code) => inFile({ code })),
        invalid: cases.invalid.map(inFile),
    });
}

/**
 * Returns an invalid case whose single error message must contain the given text.
 *
 * @param code - The code to lint.
 * @param messageText - Text the message must contain, usually what to do instead.
 */
function failsWith(code, messageText) {
    const escaped = messageText.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
    return { code, errors: [{ message: new RegExp(escaped) }] };
}

runBuiltin("no-restricted-syntax", {
    valid: [
        "const values = [3, 1]; values.sort((left, right) => left - right);",
        "const scores = { a: 1 }; scores.a = 2;",
        "function make(): number | undefined { return undefined; }",
        "for (const value of [1, 2]) { void value; }",
    ],
    invalid: [
        failsWith("const scores = { a: 1 }; for (const key in scores) { void key; }",
            "loop over an array of keys"),
        failsWith("async function load(): Promise<void> {}", "let the control layer wait"),
        failsWith("const load = async () => 1;", "let the control layer wait"),
        failsWith("declare const pending: Promise<number>; export const value = await pending;",
            "let the control layer wait"),
        failsWith("const scores: Record<string, number> = { a: 1 }; delete scores.a;",
            "build a new object"),
        failsWith("const values = [1, 2]; values.length = 0;", "use splice"),
        failsWith("const values = [1, 2]; values.length--;", "use push or splice"),
        failsWith("const empty = null;", "use undefined"),
        failsWith("let maybe: number | null;", "use undefined"),
        failsWith("const values = [3, 1]; values.sort();", "pass a comparator"),
        failsWith("const values = [3, 1]; values.toSorted();", "pass a comparator"),
    ],
});

runBuiltin("no-restricted-properties", {
    valid: ["const keys = ['a', 'b']; void keys;", "const floor = Math.floor(2.5); void floor;"],
    invalid: [
        failsWith("Object.keys({ a: 1 });", "keep the keys in an array"),
        failsWith("Object.values({ a: 1 });", "keep the keys in an array"),
        failsWith("Object.entries({ a: 1 });", "keep the keys in an array"),
        failsWith("const roll = Math.random();", "seeded random generator"),
    ],
});

runBuiltin("no-restricted-globals", {
    valid: ["const tick = 3; void tick;"],
    invalid: [
        failsWith("const now = Date.now();", "tick count"),
        failsWith("const when = new Date();", "tick count"),
        failsWith("console.log('moved');", "return an event"),
        failsWith("setTimeout(() => undefined, 10);", "count ticks"),
        failsWith("setInterval(() => undefined, 10);", "count ticks"),
        failsWith("queueMicrotask(() => undefined);", "count ticks"),
    ],
});

runBuiltin("no-restricted-imports", {
    valid: [
        "import { roll } from './random';",
        "import { rules } from '@cogs/engine/rules';",
        "import { preview } from '../preview';",
    ],
    invalid: [
        failsWith("import { board } from '../view/board';", "Move what both need into src/rules"),
        failsWith("import { input } from '../control';", "Move what both need into src/rules"),
        failsWith("import { log } from '@cogs/engine';", "only @cogs/engine/rules"),
        failsWith("import { node } from '@cogs/engine/view';", "only @cogs/engine/rules"),
    ],
});

runBuiltin("no-restricted-imports", {
    valid: [
        "import { expect } from '@cogs/engine/testing';",
        "import { GameHost } from '@cogs/engine';",
        "import { defineGame } from '@cogs/engine/rules';",
        "import { move } from './move';",
    ],
    invalid: [
        failsWith("import { board } from '../view/board';", "Move what both need into src/rules"),
        failsWith("import { input } from '../control';", "Move what both need into src/rules"),
    ],
}, safeSubsetTestRules, "no-restricted-imports in a test beside the rules");

runLocal("no-array-holes", {
    valid: ["const values = [1, 2, 3];", "const values: number[] = [];"],
    invalid: [
        failsWith("const values = [1, , 3];", "give every slot a value"),
        failsWith("const values = new Array(3);", "pushes each value"),
        failsWith("const values = Array(3);", "pushes each value"),
    ],
});

runLocal("no-bare-division", {
    valid: [
        "const half = Math.floor(7 / 2);",
        "const half = Math.trunc(-7 / 2);",
        "const quarter = 7 * 0.25;",
    ],
    invalid: [
        failsWith("const half = 6 / 2;", "wrap the division in Math.floor"),
        failsWith("const half = Math.floor(6 / 2 + 1);", "wrap the division in Math.floor"),
        failsWith("const half = Math.round(6 / 2);", "wrap the division in Math.floor"),
        failsWith("let total = 6; total /= 2;", "wrap the division in Math.floor"),
    ],
});

runLocal("no-collection-iteration", {
    valid: [
        "const scores = new Map<string, number>(); scores.get('a'); scores.set('a', 1);",
        "const seen = new Set<number>(); seen.has(1);",
        "const values = [1, 2]; for (const value of values) { void value; } values.forEach(() => {});",
    ],
    invalid: [
        failsWith("const scores = new Map<string, number>(); for (const entry of scores) {}",
            "keep the keys in an array"),
        failsWith("const seen = new Set<number>(); for (const value of seen) {}",
            "keep the keys in an array"),
        failsWith("const seen: ReadonlySet<number> = new Set(); const copy = [...seen];",
            "keep the keys in an array"),
        failsWith("const scores = new Map<string, number>(); scores.forEach(() => {});",
            "keep the keys in an array"),
        failsWith("const scores = new Map<string, number>(); for (const key of scores.keys()) {}",
            "keep the keys in an array"),
        failsWith("const seen = new Set<number>(); const values = Array.from(seen);",
            "keep the keys in an array"),
    ],
});

runLocal("no-number-text", {
    valid: [
        "const name = 'cog'; const text = `hello ${name}`;",
        "const total = 1 + 2;",
        "const text = 'a' + 'b';",
    ],
    invalid: [
        failsWith("const count = 3; const text = `count ${count}`;", "string.format"),
        failsWith("const count = 3; const text = 'count ' + count;", "string.format"),
        failsWith("const count = 3; const text = count + ' cogs';", "string.format"),
        failsWith("let text = 'count '; text += 3;", "string.format"),
        failsWith("const count: number | undefined = 3; const text = `${count}`;", "string.format"),
    ],
});

describe("the repository's ESLint config", () => {
    const eslint = new ESLint({ cwd: repoRoot });

    /**
     * Returns the settings the repository's config gives a rule for a file, or undefined when the
     * rule is not on for it. The file need not exist.
     *
     * @param file - The file, relative to the repository.
     * @param rule - The rule name.
     */
    async function ruleSettings(file, rule) {
        const config = await eslint.calculateConfigForFile(join(repoRoot, file));
        return config.rules?.[rule];
    }

    it("gives the whole subset to src/rules and src/bots", async () => {
        for (const file of ["apps/demo/src/rules/move.ts", "apps/demo/src/bots/greedy.ts",
            "packages/engine/src/rules/rng.ts", "apps/demo/src/rules/move.test.ts"]) {
            for (const rule of Object.keys(safeSubsetRules)) {
                assert.ok(await ruleSettings(file, rule), `${rule} is off for ${file}`);
            }
        }
    });

    it("leaves the subset off outside them", async () => {
        for (const file of ["apps/demo/src/view/board.ts", "apps/demo/src/main.ts",
            "packages/engine/src/game/host.ts"]) {
            for (const rule of Object.keys(safeSubsetRules)) {
                // on everywhere for debug imports, which debug-boundary.test.mjs checks
                if (rule !== "no-restricted-imports") {
                    assert.equal(await ruleSettings(file, rule), undefined, `${rule} is on for ${file}`);
                }
            }
            const [, { patterns }] = await ruleSettings(file, "no-restricted-imports");
            assert.deepEqual(patterns, [debugImports], `the import ban is wrong for ${file}`);
        }
    });

    it("lifts the engine import ban only for tests beside the rules", async () => {
        const patternCount = async (file) =>
            (await ruleSettings(file, "no-restricted-imports"))[1].patterns.length;
        assert.equal(await patternCount("apps/demo/src/rules/move.ts"), 3);
        assert.equal(await patternCount("apps/demo/src/rules/move.test.ts"), 2);
        assert.equal(await patternCount("apps/demo/src/bots/greedy.test.ts"), 2);
    });

    it("fails a rules file that breaks the subset", async () => {
        // linted as the fixture's rules file, which exists and is in a script project
        const [result] = await eslint.lintText("export const roll = Math.random();\n",
            { filePath: join(repoRoot, "tests/fixtures/scripts/src/rules/tally.ts") });
        const failed = result.messages.filter((message) => message.severity === 2)
            .map((message) => message.ruleId);
        assert.ok(failed.includes("no-restricted-properties"), `reported: ${failed.join(", ")}`);
    });
});
