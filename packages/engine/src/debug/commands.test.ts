// the testing library first: it fakes the natives that commands.ts needs as it loads
import { describe, expect, fakeConsole, it } from "../testing";

import { defineCommand } from "./commands";

describe("defineCommand", () => {
    it("adds a command with its help and tier", () => {
        defineCommand({ name: "wave", help: "waves", tier: "display", run: (_args, out) => out("a wave") });
        expect(fakeConsole.commands.get("wave")).toEqual({ help: "waves", tier: "display", args: [] });
        expect(fakeConsole.run("wave")).toEqual(["a wave"]);
    });

    it("hands run each value by name, typed by its argument", () => {
        let total = 0;
        let seen: unknown;
        defineCommand({
            name: "values",
            help: "takes one of each",
            tier: "dev",
            args: [
                { name: "count", type: "int" },
                { name: "factor", type: "number" },
                { name: "loud", type: "bool" },
                { name: "word", type: "text" },
                { name: "side", type: "choice", choices: ["left", "right"] },
                { name: "key", type: "key" },
                { name: "note", type: "rest" },
            ],
            run: (args) => {
                // these assignments compile only when run sees each argument's own type
                const side: "left" | "right" = args.side;
                const texts: string[] = [args.word, side, args.key, args.note];
                const loud: boolean = args.loud;
                total = args.count * args.factor;
                seen = [loud, texts];
            },
        });
        expect(fakeConsole.run('values 3 1.5 on "two words" right F5 all the rest')).toEqual([]);
        expect(total).toBe(4.5);
        expect(seen).toEqual([true, ["two words", "right", "F5", "all the rest"]]);
    });

    it("leaves an optional argument undefined", () => {
        defineCommand({
            name: "maybe",
            help: "takes a number or not",
            tier: "display",
            args: [{ name: "count", type: "int", optional: true }],
            run: ({ count }, out) => {
                const orNone: number | undefined = count;
                out(orNone === undefined ? "none" : `got ${tostring(orNone)}`);
            },
        });
        expect(fakeConsole.run("maybe")).toEqual(["none"]);
        expect(fakeConsole.run("maybe 4")).toEqual(["got 4"]);
    });

    it("runs nothing for a line that does not parse", () => {
        let runs = 0;
        defineCommand({
            name: "strict",
            help: "takes one number",
            tier: "display",
            args: [{ name: "count", type: "int" }],
            run: () => {
                runs++;
            },
        });
        expect(fakeConsole.run("strict")).toEqual(["strict: <count> is missing", "usage: strict <count>"]);
        expect(fakeConsole.run("strict many")).toHaveLength(2);
        expect(fakeConsole.run("strict 1.5")).toHaveLength(2);
        expect(fakeConsole.run("strict 1 2")).toEqual(["strict: unexpected '2'", "usage: strict <count>"]);
        expect(fakeConsole.run("unheard of")).toEqual(["there is no command 'unheard'; try list"]);
        expect(runs).toBe(0);
    });

    it("completes a fixed list, and a live one with what is typed", () => {
        const names = ["ada", "alan"];
        const prefixes: string[] = [];
        defineCommand({
            name: "call",
            help: "calls someone",
            tier: "display",
            args: [
                { name: "how", type: "choice", choices: ["softly", "loudly"] },
                {
                    name: "who",
                    type: "choice",
                    complete: (prefix) => {
                        prefixes.push(prefix);
                        return names;
                    },
                },
            ],
            run: ({ how, who }, out) => out(`${how} ${who}`),
        });
        expect(fakeConsole.complete("call ")).toEqual(["softly", "loudly"]);
        expect(fakeConsole.complete("call L")).toEqual(["loudly"]);
        expect(fakeConsole.complete("call softly al")).toEqual(["alan"]);
        expect(prefixes).toEqual(["al"]);
        expect(fakeConsole.run("call softly grace")).toHaveLength(2);
        names.push("grace");
        expect(fakeConsole.run("call softly grace")).toEqual(["softly grace"]);
        expect(fakeConsole.complete("call softly ada ")).toEqual([]);
    });

    it("prints several lines and passes on what run throws", () => {
        defineCommand({ name: "lines", help: "prints two", tier: "display", run: (_args, out) => out("one\ntwo") });
        expect(fakeConsole.run("lines")).toEqual(["one", "two"]);
        defineCommand({
            name: "broken",
            help: "throws",
            tier: "display",
            run: () => {
                throw new Error("broken on purpose");
            },
        });
        expect(() => fakeConsole.run("broken")).toThrow("broken on purpose");
    });

    it("refuses a name that is taken, keeping the first", () => {
        defineCommand({ name: "once", help: "the first", tier: "display", run: (_args, out) => out("first") });
        expect(() => {
            defineCommand({ name: "once", help: "the second", tier: "display", run: (_args, out) => out("second") });
        }).toThrow("already one of that name");
        expect(fakeConsole.run("once")).toEqual(["first"]);
    });
});
