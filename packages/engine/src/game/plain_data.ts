// Plain data: what game state, actions and events must be, so they clone, serialise and replay.
// Strings, booleans, finite numbers, arrays (Lua tables keyed 1..n) and records (string keys),
// each table reached once. Functions, cycles, shared tables, metatables (classes, Map, Set),
// mixed or holed tables and engine-handle fields are rejected with the path that holds them.
//
// An empty table is both [] and {} in Lua, so it counts as an empty array: it serialises as []
// and both [] and {} parse back to it.

type PlainTableKind = "array" | "record";

/**
 * Raises a plain-data error at a path, eg "state.units[2].sprite: a function is not plain data".
 *
 * @param path - Where the value sits.
 * @param problem - What is wrong with it.
 */
function rejectAt(path: string, problem: string): never {
    error(`${path}: ${problem}`, 0);
}

/**
 * Returns whether a record key names an engine handle, which never belongs in plain data: by
 * convention handle fields are named handle or end in Handle, eg spriteHandle.
 *
 * @param key - A record key.
 */
function isHandleKey(key: string): boolean {
    return key === "handle" || key.endsWith("Handle");
}

/**
 * Returns the path of a table's entry, with array indices from 0 as TypeScript counts them.
 *
 * @param path - The table's path.
 * @param key - A string key or a Lua array index (from 1).
 */
function entryPath(path: string, key: string | number): string {
    return typeof key === "number" ? `${path}[${key - 1}]` : `${path}.${key}`;
}

/**
 * Checks a non-table value is plain data, raising an error naming the path when it is not.
 *
 * @param value - Any value that is not a table.
 * @param path - Where it sits.
 */
function checkLeaf(value: unknown, path: string): void {
    const luaType = type(value);
    if (luaType === "string" || luaType === "boolean") {
        return;
    }
    if (luaType === "number") {
        const numberValue = value as number;
        if (numberValue !== numberValue || numberValue === Infinity || numberValue === -Infinity) {
            rejectAt(path, "NaN and infinity are not plain data");
        }
        return;
    }
    rejectAt(path, `a ${luaType} is not plain data`);
}

/**
 * Checks a table is a plain array or record, and that this is the first time it is reached;
 * raises an error naming the path when not.
 *
 * @param table - The table.
 * @param path - Where it sits.
 * @param seen - Every table reached so far, so a cycle or a shared table is caught.
 * @returns Whether it is an array (keys 1..n, or empty) or a record (string keys).
 */
function checkTable(table: object, path: string, seen: LuaSet<object>): PlainTableKind {
    if (seen.has(table)) {
        rejectAt(path, "a table reached twice (a cycle or a shared table) is not plain data");
    }
    seen.add(table);
    if (getmetatable(table) !== undefined) {
        rejectAt(path, "a table with a metatable (a class instance, Map or Set) is not plain data");
    }
    let count = 0;
    let highestIndex = 0;
    let hasStringKey = false;
    for (const [key] of pairs(table as LuaTable<AnyNotNil, unknown>)) {
        count++;
        if (typeof key === "string") {
            hasStringKey = true;
            if (isHandleKey(key)) {
                rejectAt(entryPath(path, key), "an engine handle is not plain data: keep an ID");
            }
        } else if (typeof key === "number" && math.type(key) === "integer" && key >= 1) {
            highestIndex = Math.max(highestIndex, key);
        } else {
            rejectAt(path, `the key ${tostring(key)} is neither a string nor an array index`);
        }
    }
    if (hasStringKey && highestIndex > 0) {
        rejectAt(path, "a table with both array entries and named fields is not plain data");
    }
    if (highestIndex !== count && !hasStringKey) {
        rejectAt(path, "an array with a hole is not plain data");
    }
    return hasStringKey ? "record" : "array";
}

/**
 * Returns a record's keys in byte order, so serialised text never depends on table order.
 *
 * @param record - A table checkTable called a record.
 */
function sortedRecordKeys(record: object): string[] {
    const keys: string[] = [];
    for (const [key] of pairs(record as LuaTable<string, unknown>)) {
        keys.push(key);
    }
    return keys.sort((left, right) => (left < right ? -1 : left > right ? 1 : 0));
}

/**
 * Deep-clones one value, checking it on the way.
 *
 * @param value - Any value.
 * @param path - Where it sits.
 * @param seen - Tables reached so far.
 */
function cloneValue(value: unknown, path: string, seen: LuaSet<object>): unknown {
    if (type(value) !== "table") {
        checkLeaf(value, path);
        return value;
    }
    const table = value as LuaTable<string | number, unknown>;
    checkTable(table, path, seen);
    const copy = new LuaTable<string | number, unknown>();
    for (const [key, entry] of pairs(table)) {
        copy.set(key, cloneValue(entry, entryPath(path, key), seen));
    }
    return copy;
}

/**
 * Returns a deep copy of plain data, raising an error that names the path of the first value
 * that is not plain data (a function, cycle, shared table, class instance, holed or mixed table,
 * NaN or engine-handle field).
 *
 * @param value - Plain data, eg a game's state.
 * @param rootName - What the value is called in error paths, eg "state".
 * @returns The copy; nothing in it is shared with the original.
 *
 * @example
 * ```ts
 * import { clonePlain } from "@cogs/engine";
 *
 * const before = clonePlain(state, "state");
 * ```
 */
function clonePlain<Value>(value: Value, rootName = "value"): Value {
    return cloneValue(value, rootName, new LuaSet<object>()) as Value;
}

/**
 * Checks a value is plain data without copying it, raising an error that names the path of the
 * first value that is not; see {@link clonePlain}.
 *
 * @param value - Any value.
 * @param rootName - What the value is called in error paths.
 *
 * @example
 * ```ts
 * import { checkPlain } from "@cogs/engine";
 *
 * checkPlain(action, "action");
 * ```
 */
function checkPlain(value: unknown, rootName = "value"): void {
    const seen = new LuaSet<object>();
    const visit = (current: unknown, path: string): void => {
        if (type(current) !== "table") {
            checkLeaf(current, path);
            return;
        }
        checkTable(current as object, path, seen);
        for (const [key, entry] of pairs(current as LuaTable<string | number, unknown>)) {
            visit(entry, entryPath(path, key));
        }
    };
    visit(value, rootName);
}

export { checkLeaf, checkPlain, checkTable, clonePlain, entryPath, sortedRecordKeys };
export type { PlainTableKind };
