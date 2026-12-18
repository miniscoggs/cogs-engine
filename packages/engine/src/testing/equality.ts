// Deep equality for toEqual, reporting where two values first differ.

/**
 * Returns a short description of a value for a failure message, eg `"name"`, `3`, `[3 items]`.
 *
 * @param value - Any value.
 */
function describeValue(value: unknown): string {
    if (value === undefined) {
        return "undefined";
    }
    if (typeof value === "string") {
        return `"${value}"`;
    }
    if (Array.isArray(value)) {
        return `[${value.length} items]`;
    }
    if (typeof value === "object" && value !== null) {
        return "{object}";
    }
    return tostring(value);
}

/**
 * Returns whether a value is a table that is not an array.
 *
 * @param value - Any value.
 */
function isRecord(value: unknown): value is Record<string, unknown> {
    return typeof value === "object" && value !== null && !Array.isArray(value);
}

/**
 * Returns the keys of a record in a stable order, so the first difference reported is always the
 * same one.
 *
 * @param record - A plain table.
 */
function sortedKeys(record: Record<string, unknown>): string[] {
    // tostring: a Lua table can mix number and string keys, which < cannot compare
    return Object.keys(record).sort((left, right) => {
        const leftText = tostring(left);
        const rightText = tostring(right);
        return leftText < rightText ? -1 : leftText > rightText ? 1 : 0;
    });
}

/**
 * Returns where actual and expected first differ, as "at <path>: expected X, received Y", or
 * undefined when they are deeply equal. A missing key equals undefined, as it does in Lua.
 *
 * @param actual - The value under test.
 * @param expected - The value it should equal.
 * @param path - Where actual sits in the value toEqual was given; empty at the top.
 */
function findDifference(actual: unknown, expected: unknown, path: string): string | undefined {
    if (actual === expected) {
        return undefined;
    }
    if (Array.isArray(actual) && Array.isArray(expected)) {
        const length = Math.max(actual.length, expected.length);
        for (let index = 0; index < length; index++) {
            const difference = findDifference(actual[index], expected[index], `${path}[${index}]`);
            if (difference !== undefined) {
                return difference;
            }
        }
        return undefined;
    }
    if (isRecord(actual) && isRecord(expected)) {
        const keys = sortedKeys({ ...expected, ...actual });
        for (const key of keys) {
            const difference = findDifference(actual[key], expected[key], `${path}.${key}`);
            if (difference !== undefined) {
                return difference;
            }
        }
        return undefined;
    }
    const where = path === "" ? "the top" : path;
    return `at ${where}: expected ${describeValue(expected)}, received ${describeValue(actual)}`;
}

export { describeValue, findDifference };
