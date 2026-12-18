// Plain data as text: JSON, written deterministically (record keys in byte order, no spaces) and
// read back exactly. Integers are written as integers; floats always carry a "." or exponent and
// 17 significant digits, so each parses back to the same integer or the same float.

import { checkLeaf, checkTable, entryPath, sortedRecordKeys } from "./plain_data";

const ESCAPES: Record<string, string> = { "\"": "\\\"", "\\": "\\\\", "\n": "\\n", "\r": "\\r", "\t": "\\t" };
const UNESCAPES: Record<string, string> = {
    "\"": "\"", "\\": "\\", "/": "/", b: "\b", f: "\f", n: "\n", r: "\r", t: "\t",
};

/**
 * Returns a string as a JSON string literal.
 *
 * @param text - Any string; bytes above 127 are kept as they are (UTF-8 stays UTF-8).
 */
function quote(text: string): string {
    const [escaped] = string.gsub(text, "[%c\"\\]", (character: string) =>
        ESCAPES[character] ?? string.format("\\u%04x", string.byte(character)));
    return `"${escaped}"`;
}

/**
 * Returns a finite number as JSON that parses back to the same integer or float.
 *
 * @param value - A finite number.
 */
function numberText(value: number): string {
    if (math.type(value) === "integer") {
        return string.format("%d", value);
    }
    const text = string.format("%.17g", value);
    return string.find(text, "[.e]")[0] === undefined ? `${text}.0` : text;
}

/**
 * Appends one value's text to parts, checking it is plain data.
 *
 * @param value - Any value.
 * @param path - Where it sits, for errors.
 * @param seen - Tables reached so far.
 * @param parts - The text so far, joined once at the end.
 */
function writeValue(value: unknown, path: string, seen: LuaSet<object>, parts: string[]): void {
    const luaType = type(value);
    if (luaType !== "table") {
        checkLeaf(value, path);
        if (luaType === "string") {
            parts.push(quote(value as string));
        } else if (luaType === "number") {
            parts.push(numberText(value as number));
        } else {
            parts.push(value === true ? "true" : "false");
        }
        return;
    }
    const kind = checkTable(value as object, path, seen);
    if (kind === "array") {
        const items = value as unknown[];
        parts.push("[");
        for (let index = 0; index < items.length; index++) {
            if (index > 0) {
                parts.push(",");
            }
            writeValue(items[index], entryPath(path, index + 1), seen, parts);
        }
        parts.push("]");
        return;
    }
    const record = value as Record<string, unknown>;
    parts.push("{");
    let first = true;
    for (const key of sortedRecordKeys(record)) {
        parts.push(first ? "" : ",", quote(key), ":");
        first = false;
        writeValue(record[key], entryPath(path, key), seen, parts);
    }
    parts.push("}");
}

/**
 * Serialises plain data to deterministic JSON text: the same data always gives the same text,
 * whatever order its tables were built in. Raises an error naming the path of the first value
 * that is not plain data; an empty table is written as [].
 *
 * @param value - Plain data, eg a game's state.
 * @param rootName - What the value is called in error paths, eg "state".
 *
 * @example
 * ```ts
 * import { parsePlain, serialisePlain } from "@cogs/engine";
 *
 * const text = serialisePlain(state, "state");
 * const copy = parsePlain(text);
 * ```
 */
function serialisePlain(value: unknown, rootName = "value"): string {
    const parts: string[] = [];
    writeValue(value, rootName, new LuaSet<object>(), parts);
    return parts.join("");
}

/** A cursor over JSON text; position counts bytes from 1, as Lua does. */
interface PlainTextReader {
    text: string;
    position: number;
}

/**
 * Raises a parse error at the reader's position.
 *
 * @param reader - The reader.
 * @param problem - What was wrong.
 */
function parseError(reader: PlainTextReader, problem: string): never {
    error(`parsePlain: ${problem} at byte ${reader.position}`, 0);
}

/**
 * Skips whitespace and returns the next byte as a one-character string, or "" at the end.
 *
 * @param reader - The reader, moved past the whitespace.
 */
function peek(reader: PlainTextReader): string {
    const [, end] = string.find(reader.text, "^[ \t\r\n]*", reader.position);
    reader.position = (end ?? reader.position - 1) + 1;
    return string.sub(reader.text, reader.position, reader.position);
}

/**
 * Reads a four-hex-digit \u escape's code unit, the reader on the "u".
 *
 * @param reader - The reader, moved past the digits.
 */
function readCodeUnit(reader: PlainTextReader): number {
    const digits = string.sub(reader.text, reader.position + 1, reader.position + 4);
    const code = string.find(digits, "^%x%x%x%x$")[0] === undefined ? undefined : tonumber(digits, 16);
    if (code === undefined) {
        parseError(reader, "a bad \\u escape");
    }
    reader.position += 5;
    return code;
}

/**
 * Reads a string literal, the reader on its opening quote.
 *
 * @param reader - The reader, moved past the closing quote.
 */
function readString(reader: PlainTextReader): string {
    const pieces: string[] = [];
    reader.position++;
    for (;;) {
        const [stop] = string.find(reader.text, "[\"\\]", reader.position);
        if (stop === undefined) {
            parseError(reader, "an unterminated string");
        }
        pieces.push(string.sub(reader.text, reader.position, stop - 1));
        reader.position = stop + 1;
        if (string.sub(reader.text, stop, stop) === "\"") {
            return pieces.join("");
        }
        const escape = string.sub(reader.text, reader.position, reader.position);
        if (escape !== "u") {
            const unescaped = UNESCAPES[escape];
            if (unescaped === undefined) {
                parseError(reader, "a bad escape");
            }
            pieces.push(unescaped);
            reader.position++;
            continue;
        }
        let code = readCodeUnit(reader);
        const isHighSurrogate = code >= 0xd800 && code <= 0xdbff;
        if (isHighSurrogate && string.sub(reader.text, reader.position, reader.position + 1) === "\\u") {
            reader.position++;
            const low = readCodeUnit(reader);
            code = 0x10000 + (code - 0xd800) * 0x400 + (low - 0xdc00);
        }
        pieces.push(utf8.char(code));
    }
}

/**
 * Reads one value of any kind.
 *
 * @param reader - The reader, moved past the value.
 * @param inArray - Whether the value is an array element, where null cannot be kept.
 */
function readValue(reader: PlainTextReader, inArray: boolean): unknown {
    const next = peek(reader);
    if (next === "{") {
        return readRecord(reader);
    }
    if (next === "[") {
        return readArray(reader);
    }
    if (next === "\"") {
        return readString(reader);
    }
    for (const [word, value] of [["true", true], ["false", false], ["null", undefined]] as const) {
        if (string.sub(reader.text, reader.position, reader.position + word.length - 1) === word) {
            if (value === undefined && inArray) {
                parseError(reader, "null in an array (a hole) is not plain data");
            }
            reader.position += word.length;
            return value;
        }
    }
    const [start, end] = string.find(reader.text, "^-?%d[%d.eE+-]*", reader.position);
    const parsed = start === undefined ? undefined : tonumber(string.sub(reader.text, start, end));
    if (parsed === undefined || end === undefined) {
        parseError(reader, "an unexpected character");
    }
    reader.position = end + 1;
    return parsed; // tonumber keeps "3" an integer and makes "3.0" a float
}

/**
 * Reads an array, the reader on its "[".
 *
 * @param reader - The reader, moved past the "]".
 */
function readArray(reader: PlainTextReader): unknown[] {
    const items: unknown[] = [];
    reader.position++;
    if (peek(reader) === "]") {
        reader.position++;
        return items;
    }
    for (;;) {
        items.push(readValue(reader, true));
        const separator = peek(reader);
        reader.position++;
        if (separator === "]") {
            return items;
        }
        if (separator !== ",") {
            parseError(reader, "an array missing a , or ]");
        }
    }
}

/**
 * Reads a record, the reader on its "{". A null field is left out, as undefined is.
 *
 * @param reader - The reader, moved past the "}".
 */
function readRecord(reader: PlainTextReader): Record<string, unknown> {
    const record: Record<string, unknown> = {};
    reader.position++;
    if (peek(reader) === "}") {
        reader.position++;
        return record;
    }
    for (;;) {
        if (peek(reader) !== "\"") {
            parseError(reader, "a field name that is not a string");
        }
        const key = readString(reader);
        if (peek(reader) !== ":") {
            parseError(reader, "a field missing its :");
        }
        reader.position++;
        record[key] = readValue(reader, false);
        const separator = peek(reader);
        reader.position++;
        if (separator === "}") {
            return record;
        }
        if (separator !== ",") {
            parseError(reader, "a record missing a , or }");
        }
    }
}

/**
 * Parses JSON text into plain data: what {@link serialisePlain} wrote comes back equal, with its
 * integers integers and its floats the same floats. A null field is left out, and [] and {} both
 * give an empty table. Raises an error naming the byte where the text goes wrong.
 *
 * @param text - JSON text.
 *
 * @example
 * ```ts
 * import { parsePlain } from "@cogs/engine";
 *
 * const replay = parsePlain(text);
 * ```
 */
function parsePlain(text: string): unknown {
    const reader: PlainTextReader = { text, position: 1 };
    const value = readValue(reader, false);
    if (peek(reader) !== "") {
        parseError(reader, "text after the value");
    }
    return value;
}

export { parsePlain, serialisePlain };
