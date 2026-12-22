// The words a game shows, in one typed table, so that a missing or misspelt key does not compile.

import { numberText } from "../ui/host";

/** The names of the `{name}` placeholders in a text. */
type StringsPlaceholder<Text extends string> = Text extends `${string}{${infer Name}}${infer Rest}`
    ? Name | StringsPlaceholder<Rest>
    : never;

/** What `t` takes after the key: a value for each placeholder, or nothing when there are none. */
type StringsParams<Text extends string> = [StringsPlaceholder<Text>] extends [never]
    ? []
    : [params: Readonly<Record<StringsPlaceholder<Text>, string | number>>];

/** A game's words, as {@link defineStrings} returns them. */
interface Strings<Table extends Readonly<Record<string, string>>> {
    /** Returns a key's text, with its placeholders filled in. */
    t: <Key extends keyof Table>(this: void, key: Key, ...params: StringsParams<Table[Key]>) => string;
}

/**
 * Defines the words a game shows. A `{name}` in a text, a letter then letters, digits and _, is a placeholder.
 *
 * @param table - Each text by its key.
 * @returns `t`, which looks a text up.
 *
 * @example
 * ```ts
 * import { defineStrings } from "@cogs/engine/widgets/strings";
 *
 * const { t } = defineStrings({ play: "Play", score: "Score {points}" });
 * t("score", { points: 12 }); // Score 12
 * ```
 */
function defineStrings<const Table extends Readonly<Record<string, string>>>(table: Table): Strings<Table> {
    return {
        t: (key, ...params) => {
            const values = params[0] as Readonly<Record<string, string | number>> | undefined;
            const text = table[key] as string;
            if (values === undefined) {
                return text;
            }
            const [filled] = string.gsub(text, "{(%a[%w_]*)}", (name) => {
                const value = values[name];
                return typeof value === "number" ? numberText(value) : (value ?? `{${name}}`);
            });
            return filled;
        },
    };
}

export { defineStrings };
export type { Strings, StringsParams, StringsPlaceholder };
