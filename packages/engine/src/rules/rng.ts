// The seeded random generator, kept as data inside a game's state so a replay draws the same
// numbers. MINSTD (Park and Miller, multiplier 48271): every product stays below 2^53, so Lua's
// integers and JavaScript's doubles give the same sequence.

const MODULUS = 2147483647; // 2^31 - 1
const MULTIPLIER = 48271;
const FLOAT_SCALE = 0.5 ** 31; // a power of two, so the scaling is exact

/**
 * A seeded random generator's state: plain data, so it lives in a game's state, is cloned with it
 * and survives a snapshot. Always between 1 and 2147483646.
 */
interface RulesRng {
    current: number;
}

/**
 * Returns whether a value is a whole number.
 *
 * @param value - Any number.
 */
function isWhole(value: number): boolean {
    return Math.floor(value) === value;
}

/**
 * Creates a random generator from a seed. Any whole number is a valid seed, including 0 and
 * negatives; seeds 1 to 2147483646 start the generator at themselves.
 *
 * @param seed - A whole number, eg the seed a game's initial(seed) receives.
 * @returns A generator to keep in the game's state.
 *
 * @example
 * ```ts
 * import { createRng, nextInt } from "@cogs/engine/rules";
 *
 * const rng = createRng(seed);
 * const roll = nextInt(rng, 6) + 1;
 * ```
 */
function createRng(seed: number): RulesRng {
    if (!isWhole(seed)) {
        error("createRng: the seed must be a whole number", 2);
    }
    const period = MODULUS - 1;
    const wrapped = (((Math.floor(seed) - 1) % period) + period) % period; // floor keeps it a Lua integer; Lua and JavaScript differ on a negative %
    return { current: wrapped + 1 };
}

/**
 * Advances a generator and returns its new value, between 1 and 2147483646.
 *
 * @param rng - The generator, changed in place.
 */
function nextRaw(rng: RulesRng): number {
    rng.current = (rng.current * MULTIPLIER) % MODULUS;
    return rng.current;
}

/**
 * Returns a whole number from 0 up to but not including bound, with every value equally likely,
 * and advances the generator.
 *
 * @param rng - The generator, changed in place.
 * @param bound - A whole number from 1 to 2147483646.
 *
 * @example
 * ```ts
 * import { nextInt } from "@cogs/engine/rules";
 *
 * const lane = nextInt(state.rng, 3); // 0, 1 or 2
 * ```
 */
function nextInt(rng: RulesRng, bound: number): number {
    if (!isWhole(bound) || bound < 1 || bound >= MODULUS) {
        error("nextInt: the bound must be a whole number from 1 to 2147483646", 2);
    }
    const period = MODULUS - 1;
    const limit = period - (period % bound); // draws at or above it would favour the low values
    for (;;) {
        const draw = nextRaw(rng) - 1;
        if (draw < limit) {
            return draw % bound;
        }
    }
}

/**
 * Returns a number from 0 up to but not including 1 and advances the generator.
 *
 * @param rng - The generator, changed in place.
 *
 * @example
 * ```ts
 * import { nextFloat } from "@cogs/engine/rules";
 *
 * const critical = nextFloat(state.rng) < 0.1;
 * ```
 */
function nextFloat(rng: RulesRng): number {
    return (nextRaw(rng) - 1) * FLOAT_SCALE;
}

/**
 * Shuffles an array in place (Fisher-Yates) and advances the generator once per element.
 *
 * @param rng - The generator, changed in place.
 * @param items - The array to shuffle, changed in place.
 * @returns The same array.
 *
 * @example
 * ```ts
 * import { shuffle } from "@cogs/engine/rules";
 *
 * shuffle(state.rng, state.deck);
 * ```
 */
function shuffle<Item>(rng: RulesRng, items: Item[]): Item[] {
    for (let index = items.length - 1; index > 0; index--) {
        const other = nextInt(rng, index + 1);
        const item = items[index] as Item;
        items[index] = items[other] as Item;
        items[other] = item;
    }
    return items;
}

export { createRng, nextFloat, nextInt, nextRaw, shuffle };
export type { RulesRng };
