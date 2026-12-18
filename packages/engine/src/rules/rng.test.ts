import { describe, expect, it } from "../testing";
import { createRng, nextFloat, nextInt, nextRaw, shuffle } from "./rng";

describe("rng", () => {
    it("matches the published MINSTD check value", () => {
        const rng = createRng(1);
        let last = 0;
        for (let count = 0; count < 10000; count++) {
            last = nextRaw(rng);
        }
        expect(last).toBe(399268537);
        expect(math.type(last)).toBe("integer");
    });

    it("maps every seed, including 0 and negatives, to a valid state", () => {
        for (const seed of [0, -1, 2147483646, 2147483647, -2147483647, 99999999999]) {
            const rng = createRng(seed);
            expect(rng.current >= 1 && rng.current <= 2147483646).toBe(true);
            expect(nextRaw(rng) !== 0).toBe(true);
        }
        expect(createRng(0)).not.toEqual(createRng(1));
        expect(() => createRng(1.5)).toThrow("whole number");
    });

    it("draws integers below the bound, the same for the same seed", () => {
        const first = createRng(42);
        const second = createRng(42);
        for (let count = 0; count < 200; count++) {
            const value = nextInt(first, 6);
            expect(value >= 0 && value < 6 && Math.floor(value) === value).toBe(true);
            expect(nextInt(second, 6)).toBe(value);
        }
        expect(nextInt(createRng(3), 1)).toBe(0);
        expect(() => nextInt(createRng(3), 0)).toThrow("bound");
        expect(() => nextInt(createRng(3), 2.5)).toThrow("bound");
    });

    it("draws floats from 0 up to 1", () => {
        const rng = createRng(7);
        for (let count = 0; count < 200; count++) {
            const value = nextFloat(rng);
            expect(value >= 0 && value < 1).toBe(true);
        }
        expect(math.type(nextFloat(rng))).toBe("float");
    });

    it("shuffles to a permutation, the same for the same seed", () => {
        const shuffled = shuffle(createRng(5), [1, 2, 3, 4, 5, 6, 7, 8]);
        expect(shuffle(createRng(5), [1, 2, 3, 4, 5, 6, 7, 8])).toEqual(shuffled);
        expect([...shuffled].sort((left, right) => left - right)).toEqual([1, 2, 3, 4, 5, 6, 7, 8]);
        expect(shuffled).not.toEqual([1, 2, 3, 4, 5, 6, 7, 8]);
    });
});
