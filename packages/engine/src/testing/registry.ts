// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../native.d.ts" />

// The tests a bundle registers with describe, it and beforeEach, and the run the headless runner
// starts through the bundle's exports.

type TestingHook = () => void;

interface RegisteredTest {
    name: string;
    body: () => void;
    // each enclosing describe's hook list, outermost first; shared, so a beforeEach written after
    // an it still runs before it
    hookLists: TestingHook[][];
}

const registeredTests: RegisteredTest[] = [];
const suiteNames: string[] = [];
const suiteHookLists: TestingHook[][] = [[]];
let failureLines: string[] = [];
let nextFailureIndex = 0;

// frames in this module (but not its own tests) are never where a test failed
const testingModule = "packages/engine/src/testing/";
const digits = "0123456789";
const tracebackStart = "\nstack traceback:";

/**
 * Groups tests under a name; the body runs at once, registering what it contains.
 *
 * @param name - The group's name, prefixed to each test's name.
 * @param body - Registers the group's tests and hooks.
 *
 * @example
 * ```ts
 * import { describe, expect, it } from "@cogs/engine/testing";
 *
 * describe("score", () => {
 *     it("starts at zero", () => {
 *         expect(0).toBe(0);
 *     });
 * });
 * ```
 */
function describe(name: string, body: () => void): void {
    suiteNames.push(name);
    suiteHookLists.push([]);
    try {
        body();
    } finally {
        suiteNames.pop();
        suiteHookLists.pop();
    }
}

/**
 * Registers a test. A failing test is reported and the others still run.
 *
 * @param name - The test's name, after its groups' names.
 * @param body - The test; it fails if it throws.
 *
 * @example
 * ```ts
 * import { expect, it } from "@cogs/engine/testing";
 *
 * it("adds", () => {
 *     expect(1 + 1).toBe(2);
 * });
 * ```
 */
function it(name: string, body: () => void): void {
    const fullName = [...suiteNames, name].join(" > ");
    registeredTests.push({ name: fullName, body, hookLists: [...suiteHookLists] });
}

/**
 * Registers a hook that runs before each test in the enclosing describe, or in the file when
 * outside one. Outer hooks run first.
 *
 * @param hook - Runs before each test; if it throws, the test fails.
 *
 * @example
 * ```ts
 * import { beforeEach, it } from "@cogs/engine/testing";
 *
 * let items: string[] = [];
 * beforeEach(() => {
 *     items = [];
 * });
 * ```
 */
function beforeEach(hook: TestingHook): void {
    suiteHookLists[suiteHookLists.length - 1]?.push(hook);
}

/**
 * Returns where a frame's .ts or .tsx file name ends, or -1 when it names neither.
 *
 * @param frame - One line of a traceback.
 */
function fileNameEnd(frame: string): number {
    for (const extension of [".ts:", ".tsx:"]) {
        const start = frame.indexOf(extension);
        if (start >= 0) {
            return start + extension.length - 1;
        }
    }
    return -1;
}

/**
 * Returns the first TypeScript location in a traceback outside the testing module, eg
 * "apps/demo/src/rules/move.test.ts:12", or undefined when there is none.
 *
 * @param traceback - A traceback, one frame per line, with lines mapped to TypeScript.
 */
function failureLocation(traceback: string): string | undefined {
    for (const frame of traceback.split("\n")) {
        const text = frame.trim();
        const nameEnd = fileNameEnd(text);
        if (nameEnd < 0) {
            continue;
        }
        const file = text.substring(0, nameEnd);
        if (file.includes(testingModule) && !file.includes(".test.")) {
            continue;
        }
        let end = nameEnd + 1;
        while (end < text.length && digits.includes(text.charAt(end))) {
            end++;
        }
        if (end > nameEnd + 1) {
            return text.substring(0, end);
        }
    }
    return undefined;
}

/**
 * Runs every registered test whose name contains filter, each with its hooks and protected, and
 * keeps one line per failure for {@link nextFailure}.
 *
 * @param filter - Text a test's full name must contain; empty runs every test.
 * @returns The number of tests that ran.
 */
function runTests(filter: string): number {
    failureLines = [];
    nextFailureIndex = 0;
    let ran = 0;
    for (const test of registeredTests) {
        if (filter !== "" && !test.name.includes(filter)) {
            continue;
        }
        ran++;
        const failure = cogs_native.guard(() => {
            for (const hooks of test.hookLists) {
                for (const hook of hooks) {
                    hook();
                }
            }
            test.body();
        });
        if (failure === undefined) {
            continue;
        }
        const split = failure.indexOf(tracebackStart);
        const message = split < 0 ? failure : failure.substring(0, split);
        const traceback = split < 0 ? "" : failure.substring(split + 1);
        const location = failureLocation(traceback) ?? "(no TypeScript location)";
        const oneLine = message.split("\n").join(" ");
        failureLines.push(`${location}: ${test.name}: ${oneLine}`);
    }
    return ran;
}

/**
 * Returns the next failure line from the last {@link runTests}, or undefined when there are no
 * more.
 */
function nextFailure(): string | undefined {
    const line = failureLines[nextFailureIndex];
    nextFailureIndex++;
    return line;
}

export { beforeEach, describe, it, nextFailure, runTests };
export type { TestingHook };
