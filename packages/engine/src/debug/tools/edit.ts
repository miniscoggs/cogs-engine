// Editing the game's state while it runs: the `set` command, and controls in place of the values of
// the `state` window. Imported by a game's debug entry.

import { appHooks } from "../../app/hooks";
import type { AppHooksGame } from "../../app/hooks";
import { checkTable, sortedRecordKeys } from "../../game/plain_data";
import { serialisePlain } from "../../game/plain_text";
import { dispatchDebug } from "../actions";
import { defineCommand } from "../commands";
import { readStateValue, stateDisplay } from "../displays/state";
import type { StateDrawValue } from "../displays/state";
import * as imgui from "../imgui";
import requireLibrary from "../require_library";
import { setValue, setValueProblem, valueAt } from "./set_value";
import type { SetValueLeaf } from "./set_value";

requireLibrary("tools/edit", "tools", "tools_linked");

const SWITCH_WORDS: Record<string, boolean> = { on: true, true: true, off: false, false: false };

let running: AppHooksGame | undefined;

/**
 * Returns the paths of the values that start with a prefix, in any case, looking only into the tables
 * that can hold one.
 *
 * @param state - The game's state.
 * @param prefix - What is typed of a path.
 */
function valuePaths(state: unknown, prefix: string): string[] {
    const wanted = prefix.toLowerCase();
    const paths: string[] = [];
    const visit = (value: unknown, path: string): void => {
        const found = path.toLowerCase();
        if (type(value) !== "table") {
            if (found.startsWith(wanted)) {
                paths.push(path);
            }
            return;
        }
        const start = path === "" ? "" : `${path}.`;
        if (!start.toLowerCase().startsWith(wanted) && !wanted.startsWith(start.toLowerCase())) {
            return;
        }
        if (checkTable(value as object, path, new LuaSet<object>()) === "array") {
            (value as unknown[]).forEach((entry, index) => {
                visit(entry, `${start}${tostring(index)}`);
            });
            return;
        }
        for (const key of sortedRecordKeys(value as object)) {
            visit((value as Record<string, unknown>)[key], `${start}${key}`);
        }
    };
    if (type(state) === "table") {
        visit(state, "");
    }
    return paths;
}

/**
 * Reads what was typed as a value of the type another has; undefined when it is not one.
 *
 * @param text - What was typed.
 * @param old - The other.
 */
function readLike(text: string, old: unknown): SetValueLeaf | undefined {
    if (typeof old === "number") {
        return tonumber(text);
    }
    return typeof old === "boolean" ? SWITCH_WORDS[text.toLowerCase()] : text;
}

defineCommand({
    name: "set",
    help: "sets a value of the game's state, eg set cogs.2.lane 1",
    tier: "dev",
    args: [
        { name: "path", type: "choice", complete: (prefix) => valuePaths(running?.state, prefix) },
        { name: "value", type: "rest" },
    ],
    run: ({ path, value }, out) => {
        const old = valueAt(running?.state, path);
        const read = readLike(value, old);
        // asked first, as an action the rules throw on would stop the game
        const problem = read === undefined ? `'${value}' is not a ${type(old)}` : setValueProblem(running?.state, path, read);
        if (read === undefined || problem !== undefined) {
            out(`set: ${problem ?? ""}`);
            return;
        }
        if (dispatchDebug(setValue, { path, value: read })) {
            out(`${path} is now ${serialisePlain(valueAt(running?.state, path))}`);
        }
    },
});

/**
 * Draws the control that fits a value and returns what it is now.
 *
 * @param label - Its label.
 * @param value - The value.
 */
function drawControl(label: string, value: SetValueLeaf): SetValueLeaf {
    if (typeof value === "boolean") {
        return imgui.checkbox(label, value);
    }
    if (typeof value === "string") {
        return imgui.inputText(label, value);
    }
    const whole = math.type(value) === "integer";
    return imgui.dragNumber(label, value, { whole, speed: whole ? 0.1 : 0.01 });
}

/** Draws a value to be edited, or only read when no path leads to it, eg for a key with a dot in it. */
const editValue: StateDrawValue = (key, value, path) => {
    // "state.cogs[2].lane" to "cogs.2.lane"
    const [dotted] = string.gsub(path, "%[(%d+)%]", ".%1");
    const statePath = dotted.substring(dotted.indexOf(".") + 1);
    if (key === "" || valueAt(running?.state, statePath) !== value) {
        readStateValue(key, value, path);
        return;
    }
    const edited = drawControl(key, value as SetValueLeaf); // plain data that is not a table
    if (edited !== value) {
        dispatchDebug(setValue, { path: statePath, value: edited });
    }
};

stateDisplay.drawGameValue = editValue;

appHooks.started.push((app) => {
    running = app;
});
