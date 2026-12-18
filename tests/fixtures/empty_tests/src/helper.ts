// A project with no *.test.ts files: CTest expects running its test bundle to fail.

/**
 * Returns twice a number.
 *
 * @param value - The number to double.
 */
function double(value: number): number {
    return value * 2;
}

export default double;
