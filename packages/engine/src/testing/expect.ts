// expect(value) and its matchers. A failed check raises a plain string error with no position; the
// runner finds the test's line from the traceback.

import { describeValue, findDifference } from "./equality";

/**
 * Raises a failed check's message.
 *
 * @param message - What was expected and what was received.
 */
function fail(message: string): never {
    error(message, 0);
}

/**
 * Returns whether a value is truthy as JavaScript defines it. Lua counts 0 and "" as true, so the
 * test cannot be left to the language.
 *
 * @param value - Any value.
 */
function isTruthy(value: unknown): boolean {
    if (value === undefined || value === false || value === 0 || value === "") {
        return false;
    }
    return !(typeof value === "number" && value !== value);
}

/**
 * Returns the text of a thrown value: a string as it is, a TypeScript Error's message.
 *
 * @param thrown - What a function threw.
 */
function thrownText(thrown: unknown): string {
    if (typeof thrown === "string") {
        return thrown;
    }
    if (typeof thrown === "object" && thrown !== null && "message" in thrown) {
        const message = thrown.message;
        if (typeof message === "string") {
            return message;
        }
    }
    return describeValue(thrown);
}

/**
 * The checks on one value; {@link ExpectMatchers.not} gives the same checks reversed.
 */
class ExpectMatchers {
    private readonly actual: unknown;
    private readonly negated: boolean;

    constructor(actual: unknown, negated: boolean) {
        this.actual = actual;
        this.negated = negated;
    }

    /** The same checks, each passing where it would have failed. */
    get not(): ExpectMatchers {
        return new ExpectMatchers(this.actual, !this.negated);
    }

    /**
     * Checks the value is the same as expected (===: equal primitives or the same table).
     *
     * @param expected - The value it should be.
     */
    toBe(expected: unknown): void {
        const pass = this.actual === expected;
        this.check(pass, `expected ${describeValue(this.actual)} ${this.negation()}to be ${describeValue(expected)}`);
    }

    /**
     * Checks the value deeply equals expected. A missing key and an undefined one are equal.
     * Failures name the path that differs.
     *
     * @param expected - The value it should equal.
     */
    toEqual(expected: unknown): void {
        const difference = findDifference(this.actual, expected, "");
        if (this.negated) {
            this.check(difference === undefined, `expected ${describeValue(this.actual)} not to equal ${describeValue(expected)}`);
            return;
        }
        if (difference !== undefined) {
            fail(`toEqual: values differ ${difference}`);
        }
    }

    /** Checks the value is truthy as JavaScript defines it: not undefined, false, 0, "" or NaN. */
    toBeTruthy(): void {
        this.check(isTruthy(this.actual), `expected ${describeValue(this.actual)} ${this.negation()}to be truthy`);
    }

    /**
     * Checks a string or array has the given length.
     *
     * @param length - The length it should have.
     */
    toHaveLength(length: number): void {
        const actual = this.actual;
        if (typeof actual !== "string" && !Array.isArray(actual)) {
            fail(`toHaveLength: expected a string or an array, received ${describeValue(actual)}`);
        }
        const pass = actual.length === length;
        this.check(pass, `expected length ${this.negation()}to be ${length}, received ${actual.length}`);
    }

    /**
     * Checks the value is a function that throws when called with no arguments.
     *
     * @param expected - Text the thrown message must contain, if given.
     */
    toThrow(expected?: string): void {
        const actual = this.actual;
        if (typeof actual !== "function") {
            fail(`toThrow: expected a function, received ${describeValue(actual)}`);
        }
        const [returned, thrown] = pcall(actual as () => unknown);
        if (returned) {
            this.check(false, "expected the function to throw, but it returned");
            return;
        }
        const text = thrownText(thrown);
        if (expected === undefined) {
            this.check(true, `expected the function not to throw, but it threw "${text}"`);
            return;
        }
        const pass = text.includes(expected);
        this.check(pass, `expected the function ${this.negation()}to throw "${expected}", but it threw "${text}"`);
    }

    /** "not " when the checks are reversed, so messages read either way. */
    private negation(): string {
        return this.negated ? "not " : "";
    }

    /**
     * Fails with message unless pass, or, when reversed, unless not pass.
     *
     * @param pass - Whether the unreversed check passed.
     * @param message - The failure message, already worded for this direction.
     */
    private check(pass: boolean, message: string): void {
        if (pass === this.negated) {
            fail(message);
        }
    }
}

/**
 * Starts a check on a value.
 *
 * @param actual - The value under test.
 * @returns Its matchers: toBe, toEqual, toThrow, toBeTruthy, toHaveLength, and not.
 *
 * @example
 * ```ts
 * import { expect, it } from "@cogs/engine/testing";
 *
 * it("keeps the score", () => {
 *     expect({ score: 3 }).toEqual({ score: 3 });
 *     expect([1, 2]).not.toHaveLength(3);
 * });
 * ```
 */
function expect(actual: unknown): ExpectMatchers {
    return new ExpectMatchers(actual, false);
}

export { expect, ExpectMatchers };
