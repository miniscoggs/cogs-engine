// Shallow comparison of props, dependency lists and style values.

/**
 * Returns whether two values are the same, or are tables whose entries are the same. Compares by
 * key, so arrays with holes compare correctly.
 *
 * @param left - One value.
 * @param right - The other.
 */
function shallowEqual(left: unknown, right: unknown): boolean {
    if (left === right) {
        return true;
    }
    if (typeof left !== "object" || typeof right !== "object" || left === null || right === null) {
        return false;
    }
    const leftFields = left as Record<string, unknown>;
    const rightFields = right as Record<string, unknown>;
    for (const key in leftFields) {
        if (leftFields[key] !== rightFields[key]) {
            return false;
        }
    }
    for (const key in rightFields) {
        if (leftFields[key] === undefined) {
            return false;
        }
    }
    return true;
}

export { shallowEqual };
