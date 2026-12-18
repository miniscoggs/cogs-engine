// Tests the rules safe subset's lint (tools/eslint/): each built-in rule as the subset configures
// it, and each local rule, with ESLint's RuleTester.

import { after, describe, it } from "node:test";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

import { RuleTester } from "eslint";
import { builtinRules } from "eslint/use-at-your-own-risk";
import tseslint from "typescript-eslint";

import plugin from "../plugin.mjs";
import { safeSubsetRules } from "../safe-subset.mjs";

RuleTester.describe = describe;
RuleTester.it = it;
RuleTester.itOnly = it.only;
RuleTester.afterAll = after;

const fixtureDir = join(dirname(fileURLToPath(import.meta.url)), "fixture");
const typedTester = new RuleTester({
    languageOptions: {
        parser: tseslint.parser,
        parserOptions: { project: "./tsconfig.json", tsconfigRootDir: fixtureDir },
    },
});
const typedFile = join(fixtureDir, "file.ts");

/**
 * Runs a built-in rule with the options the safe subset gives it.
 *
 * @param name - The rule name, eg "no-restricted-syntax".
 * @param cases - RuleTester's valid and invalid cases, without options.
 */
function runBuiltin(name, cases) {
    const options = safeSubsetRules[name].slice(1);
    const withOptions = (testCase) => ({ ...testCase, options, filename: typedFile });
    typedTester.run(name, builtinRules.get(name), {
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
