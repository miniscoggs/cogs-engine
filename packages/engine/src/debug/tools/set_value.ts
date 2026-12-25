// The debug action that changes one value of a game's state. It needs no debug library, so that a
// headless bundle can import it to replay a report that holds one.

import { defineDebugAction } from "../actions";

/** What a value that can be set may be. */
type SetValueLeaf = boolean | number | string;

interface SetValuePayload {
    /** The keys to it from the state, with dots between and arrays counted from 0, eg "cogs.2.lane". */
    path: string;
    value: SetValueLeaf;
}

/** The table that holds a value, and its key there. */
interface SetValuePlace {
    table: LuaTable<string | number, unknown>;
    key: string | number;
}

/**
 * Returns where in a state a path leads; undefined when nothing is there.
 *
 * @param state - The state.
 * @param path - The path.
 */
function findPlace(state: unknown, path: string): SetValuePlace | undefined {
    let place: SetValuePlace | undefined;
    let value = state;
    for (const segment of path.split(".")) {
        if (type(value) !== "table") {
            return undefined;
        }
        const table = value as LuaTable<string | number, unknown>;
        const index = string.match(segment, "^%d+$")[0] === undefined ? undefined : math.tointeger(tonumber(segment) ?? -1);
        const key = index !== undefined && table.has(index + 1) ? index + 1 : segment;
        if (!table.has(key)) {
            return undefined;
        }
        place = { table, key };
        value = table.get(key);
    }
    return place;
}

/**
 * Returns the value at a path of a state; undefined when there is none.
 *
 * @param state - The state.
 * @param path - The path, eg "cogs.2.lane".
 */
function valueAt(state: unknown, path: string): unknown {
    const place = findPlace(state, path);
    return place?.table.get(place.key);
}

/**
 * Returns why a value cannot be set; undefined when it can.
 *
 * @param state - The state.
 * @param path - Where, eg "cogs.2.lane".
 * @param value - The new value.
 */
function setValueProblem(state: unknown, path: string, value: unknown): string | undefined {
    const old = valueAt(state, path);
    if (old === undefined) {
        return `the state has no '${path}'`;
    }
    if (type(old) === "table") {
        return `'${path}' is a table: set the values in it`;
    }
    if (type(value) !== type(old)) {
        return `'${path}' is a ${type(old)}, not a ${type(value)}`;
    }
    if (typeof value === "number" && !Number.isFinite(value)) {
        return `'${path}' must be a finite number`;
    }
    return undefined;
}

/**
 * Returns a number as the kind of Lua number that another is, since a whole float reads "3.0" and an
 * integer "3"; a fraction stays one.
 *
 * @param value - The number.
 * @param old - The number it replaces.
 */
function likeOld(value: number, old: number): number {
    return math.type(old) === "float" ? value / 1 : (math.tointeger(value) ?? value); // dividing gives a float
}

/** Sets a value of the state to another of its type; throws when it cannot. */
const setValue = defineDebugAction("set", (state: unknown, { path, value }: SetValuePayload): never[] => {
    const problem = setValueProblem(state, path, value);
    const place = findPlace(state, path);
    if (problem !== undefined || place === undefined) {
        throw new Error(problem);
    }
    const old = place.table.get(place.key);
    place.table.set(place.key, typeof value === "number" ? likeOld(value, old as number) : value);
    return [];
});

export { setValue, setValueProblem, valueAt };
export type { SetValueLeaf, SetValuePayload };
