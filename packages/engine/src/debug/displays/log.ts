// The `log` window: the actions and events of the running game, newest first. Imported by a game's
// debug entry.

import { appHooks } from "../../app/hooks";
import { serialisePlain } from "../../game/plain_text";
import type { GameStampedEvent } from "../../game/host";
import { defineDisplay } from "../displays";
import * as imgui from "../imgui";

interface LogEntry {
    /** Ticks run before it; absent for a turn-based game. */
    tick?: number;
    kind: "action" | "rejected" | "event";
    type: string;
    summary: string;
}

const ENTRIES_KEPT = 1000;
const ENTRIES_SHOWN = 200;
const SUMMARY_LENGTH = 100;

const entries: LogEntry[] = []; // oldest first
let held: LogEntry[] | undefined; // what is shown while not following
let filter = "";

/**
 * Returns an action's or event's type and, on one line, the rest of it.
 *
 * @param payload - A plain-data action or event.
 */
function describe(payload: unknown): { type: string; summary: string } {
    if (type(payload) !== "table") {
        return { type: "", summary: serialisePlain(payload) };
    }
    const rest: Record<string, unknown> = {};
    let typeName = "";
    let hasRest = false;
    for (const [key, value] of pairs(payload as Record<string, unknown>)) {
        if (key === "type") {
            typeName = tostring(value);
        } else {
            rest[key] = value;
            hasRest = true;
        }
    }
    const text = hasRest ? serialisePlain(rest) : "";
    return { type: typeName, summary: text.length > SUMMARY_LENGTH ? `${text.substring(0, SUMMARY_LENGTH)}...` : text };
}

/**
 * Adds an entry, dropping the oldest past the number kept.
 *
 * @param entry - The entry.
 */
function record(entry: LogEntry): void {
    entries.push(entry);
    if (entries.length > ENTRIES_KEPT) {
        entries.shift();
    }
}

/**
 * Records events as they come from the host.
 *
 * @param events - The events, in order.
 */
function recordEvents(events: GameStampedEvent<unknown>[]): void {
    for (const { tick, event } of events) {
        record({ tick, kind: "event", ...describe(event) });
    }
}

/**
 * Returns the newest entries whose type holds the filter's text, newest first, and how many do.
 *
 * @param from - The entries, oldest first.
 */
function matching(from: readonly LogEntry[]): { shown: LogEntry[]; count: number } {
    const wanted = filter.toLowerCase();
    const found = from.filter((entry) => entry.type.toLowerCase().includes(wanted));
    return { shown: found.slice(-ENTRIES_SHOWN).reverse(), count: found.length };
}

/** Draws the window. */
function draw(): void {
    filter = imgui.inputText("filter", filter);
    imgui.sameLine();
    // newest first, so following needs no scrolling and stopping holds the list still
    held = imgui.checkbox("follow", held === undefined) ? undefined : (held ?? [...entries]);
    const { shown, count } = matching(held ?? entries);
    imgui.text(`${shown.length} of ${count}, newest first`);
    imgui.beginChild("entries");
    if (imgui.beginTable("entries", 4)) {
        imgui.tableHeaders(["tick", "kind", "type", "payload"]);
        for (const entry of shown) {
            imgui.tableNextRow();
            imgui.tableNextColumn();
            imgui.text(entry.tick === undefined ? "-" : tostring(entry.tick));
            imgui.tableNextColumn();
            imgui.text(entry.kind);
            imgui.tableNextColumn();
            imgui.text(entry.type);
            imgui.tableNextColumn();
            imgui.textWrapped(entry.summary);
        }
        imgui.endTable();
    }
    imgui.endChild();
}

appHooks.started.push((app) => {
    entries.splice(0);
    held = undefined;
    filter = "";
    app.host.listen({
        accepted: ({ tick, action }, events) => {
            record({ tick, kind: "action", ...describe(action) });
            recordEvents(events);
        },
        rejected: ({ tick, action, error: message }) => {
            const { type: typeName, summary } = describe(action);
            const [firstLine] = message.split("\n");
            record({ tick, kind: "rejected", type: typeName, summary: summary === "" ? (firstLine ?? "") : `${summary} ${firstLine}` });
        },
        ticked: (_ticks, events) => {
            recordEvents(events);
        },
    });
});

defineDisplay({ name: "log", title: "Log", size: { width: 720, height: 420 }, draw });
