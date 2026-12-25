// The `state` window: the game's state and the app's, as trees. Imported by a game's debug entry.

import { appHooks } from "../../app/hooks";
import type { AppHooksGame } from "../../app/hooks";
import { checkTable, entryPath, sortedRecordKeys } from "../../game/plain_data";
import { serialisePlain } from "../../game/plain_text";
import { defineDisplay } from "../displays";
import * as imgui from "../imgui";

/** Draws the row of a value that is not a table, eg to read it or to edit it. */
type StateDrawValue = (this: void, key: string, value: unknown, path: string) => void;

const ARRAY_ENTRIES_SHOWN = 100;

let running: AppHooksGame | undefined;

/**
 * Draws one value of a tree: a table as a node that opens onto its entries, anything else with
 * drawValue.
 *
 * @param key - What the row is labelled.
 * @param value - Plain data.
 * @param path - Where it sits, eg "state.units[2]".
 * @param drawValue - Draws what is not a table.
 */
function drawEntry(key: string, value: unknown, path: string, drawValue: StateDrawValue): void {
    if (type(value) !== "table") {
        drawValue(key, value, path);
        return;
    }
    const table = value as object;
    const isArray = checkTable(table, path, new LuaSet<object>()) === "array";
    const keys = isArray ? undefined : sortedRecordKeys(table);
    const size = keys === undefined ? (table as unknown[]).length : keys.length;
    // the id is what follows ###, so a node stays open as its size changes
    if (!imgui.treeNode(`${key} (${size})###${key}`)) {
        return;
    }
    drawEntries(table, keys, path, drawValue);
    imgui.treePop();
}

/**
 * Draws a table's entries, only the first of a long array.
 *
 * @param table - The table.
 * @param keys - A record's keys in order; undefined for an array.
 * @param path - Where the table sits.
 * @param drawValue - Draws what is not a table.
 */
function drawEntries(table: object, keys: string[] | undefined, path: string, drawValue: StateDrawValue): void {
    if (keys !== undefined) {
        const record = table as Record<string, unknown>;
        for (const key of keys) {
            drawEntry(key, record[key], entryPath(path, key), drawValue);
        }
        return;
    }
    const array = table as unknown[];
    const shown = Math.min(array.length, ARRAY_ENTRIES_SHOWN);
    for (let index = 0; index < shown; index++) {
        const entryAt = entryPath(path, index + 1); // entryPath counts as Lua does
        drawEntry(`[${index}]`, array[index], entryAt, drawValue);
    }
    if (array.length > shown) {
        imgui.text(`... and ${array.length - shown} more`);
    }
}

/** Draws a value as text. */
const readStateValue: StateDrawValue = (key, value) => {
    imgui.text(`${key}: ${serialisePlain(value)}`);
};

/** What draws the values of the game's state; ../tools/edit.ts puts controls in its place. */
const stateDisplay = { drawGameValue: readStateValue };

/**
 * Draws one of the two sections.
 *
 * @param title - Its heading.
 * @param root - What its paths start with.
 * @param state - What it shows.
 * @param drawValue - Draws what is not a table.
 */
function drawSection(title: string, root: string, state: unknown, drawValue: StateDrawValue): void {
    if (!imgui.collapsingHeader(title, { open: true })) {
        return;
    }
    if (type(state) !== "table") {
        imgui.text("none");
        return;
    }
    const table = state as object;
    const isArray = checkTable(table, root, new LuaSet<object>()) === "array";
    imgui.pushId(root); // both sections may have a key of one name
    drawEntries(table, isArray ? undefined : sortedRecordKeys(table), root, drawValue);
    imgui.popId();
}

appHooks.started.push((app) => {
    running = app;
});

defineDisplay({
    name: "state",
    title: "State",
    size: { width: 360, height: 520 },
    draw: () => {
        drawSection("Game state", "state", running?.state, stateDisplay.drawGameValue);
        drawSection("App state", "app", running?.appState, readStateValue);
    },
});

export { readStateValue, stateDisplay };
export type { StateDrawValue };
