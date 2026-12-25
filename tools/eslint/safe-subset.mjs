// The rules safe subset: what src/rules/ and src/bots/ may not use, because it behaves differently
// once compiled to Lua or is not deterministic. Every message says what to do instead.

import { debugImports } from "./debug-boundary.mjs";
import plugin from "./plugin.mjs";

const ORDER = "iterates in a different order in Lua";
const DETERMINISM = "rules must be deterministic and replayable";

const restrictedSyntax = [
    {
        selector: "ForInStatement",
        message: `for...in ${ORDER}: loop over an array of keys kept in the state.`,
    },
    {
        selector: ":function[async=true]",
        message: `async functions are not allowed in rules (${DETERMINISM}): return events and ` +
            "let the control layer wait.",
    },
    {
        selector: "AwaitExpression, ForOfStatement[await=true]",
        message: `await is not allowed in rules (${DETERMINISM}): return events and let the ` +
            "control layer wait.",
    },
    {
        selector: "UnaryExpression[operator='delete']",
        message: "delete can leave a hole that ends a Lua array: build a new object or array " +
            "without the entry.",
    },
    {
        selector: "AssignmentExpression[left.type='MemberExpression'][left.property.name='length']",
        message: "Assigning to length does not resize a Lua array: use splice, or build a new array.",
    },
    {
        selector: "UpdateExpression[argument.type='MemberExpression'][argument.property.name='length']",
        message: "Changing length does not resize a Lua array: use push or splice.",
    },
    {
        selector: "Literal[raw='null'], TSNullKeyword",
        message: "null and undefined are both nil in Lua: use undefined.",
    },
    {
        selector: "CallExpression[arguments.length=0][callee.property.name=/^(sort|toSorted)$/]",
        message: "Sorting without a comparator orders differently in Lua: pass a comparator, " +
            "eg (left, right) => left - right.",
    },
];

const restrictedProperties = [
    ...["keys", "values", "entries"].map((property) => ({
        object: "Object",
        property,
        message: `Object.${property} ${ORDER}: keep the keys in an array and loop over that.`,
    })),
    {
        object: "Math",
        property: "random",
        message: `Math.random is not allowed in rules (${DETERMINISM}): draw from the seeded ` +
            "random generator kept in the state.",
    },
];

const timerMessage = `Timers are not allowed in rules (${DETERMINISM}): count ticks in the state.`;
const restrictedGlobals = [
    {
        name: "Date",
        message: `Date is not allowed in rules (${DETERMINISM}): use the tick count in the state.`,
    },
    {
        name: "console",
        message: "console is not allowed in rules: return an event, or log from the control layer.",
    },
    ...["setTimeout", "setInterval", "clearTimeout", "clearInterval", "setImmediate",
        "queueMicrotask", "requestAnimationFrame"].map((name) => ({ name, message: timerMessage })),
];

const viewAndControlImports = {
    regex: "^\\.\\.?/(.*/)?(view|control)(/|$)",
    message: "Rules and bots may not import from src/view or src/control: they see only " +
        "state and actions. Move what both need into src/rules.",
};
const restrictedImports = {
    patterns: [
        debugImports,
        viewAndControlImports,
        {
            regex: "^@cogs/engine(?!/rules$)(/.*)?$",
            message: "Rules and bots may import only @cogs/engine/rules from the engine.",
        },
    ],
};

// the rule settings of the subset, by rule name; tools/eslint/tests checks each one
const safeSubsetRules = {
    "no-restricted-syntax": ["error", ...restrictedSyntax],
    "no-restricted-properties": ["error", ...restrictedProperties],
    "no-restricted-globals": ["error", ...restrictedGlobals],
    "no-restricted-imports": ["error", restrictedImports],
    "cogs-rules/no-array-holes": "error",
    "cogs-rules/no-bare-division": "error",
    "cogs-rules/no-collection-iteration": "error",
    "cogs-rules/no-number-text": "error",
};

const safeSubsetConfig = {
    name: "cogs/rules-safe-subset",
    files: ["**/src/rules/**/*.{ts,tsx}", "**/src/bots/**/*.{ts,tsx}"],
    plugins: { "cogs-rules": plugin },
    rules: safeSubsetRules,
};

// A test beside the rules is still held to the subset, but it runs them through a GameHost and
// @cogs/engine/testing, so it may import the rest of the engine.
const safeSubsetTestRules = {
    "no-restricted-imports": ["error", { patterns: [debugImports, viewAndControlImports] }],
};

const safeSubsetTestConfig = {
    name: "cogs/rules-safe-subset-tests",
    files: ["**/src/rules/**/*.test.{ts,tsx}", "**/src/bots/**/*.test.{ts,tsx}"],
    rules: safeSubsetTestRules,
};

export { safeSubsetConfig, safeSubsetRules, safeSubsetTestConfig, safeSubsetTestRules };
