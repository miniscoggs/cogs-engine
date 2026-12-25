// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../debug/native.d.ts" />

// A fake of the script bridge's natives and the debug console's parser. Importing this puts them in
// cogs_native, as debug code calls them while it loads: a test file imports the testing library
// before the debug code it tests. Every test in a bundle shares it.

interface FakeCommand {
    help: string;
    tier: cogs_native.DebugTier;
    args: readonly cogs_native.DebugArgument[];
}

/** The fake console, for running the commands debug code defines. */
interface FakeConsole {
    /** The commands defined, by name. */
    readonly commands: ReadonlyMap<string, Readonly<FakeCommand>>;
    /**
     * Runs a line as the console would and returns the lines printed. One that does not parse prints
     * why and the usage; what a command throws reaches the test.
     */
    run(line: string): string[];
    /** Returns what Tab would offer for a choice argument at the end of a line. */
    complete(line: string): string[];
}

const commands = new Map<string, FakeCommand>();
let printed: string[] = [];
let entryFunction: cogs_native.DebugEntry | undefined;

/**
 * Splits a line at its spaces, keeping what is in double quotes together.
 *
 * @param line - The line.
 */
function splitWords(line: string): string[] {
    const words: string[] = [];
    let rest = line.trimStart();
    while (rest !== "") {
        const quoted = rest.startsWith('"');
        const end = rest.indexOf(quoted ? '"' : " ", 1);
        words.push(rest.slice(quoted ? 1 : 0, end < 0 ? undefined : end));
        rest = end < 0 ? "" : rest.slice(end + 1).trimStart();
    }
    return words;
}

/**
 * Asks the script for the choices of an argument.
 *
 * @param name - The command's name.
 * @param index - Which argument, from 0.
 * @param prefix - What is typed of it.
 */
function choicesOf(name: string, index: number, prefix: string): readonly string[] {
    return entryFunction?.("complete", name, index, prefix) ?? [];
}

/**
 * Reads a word as an argument's value; undefined when it is not one.
 *
 * @param name - The command's name.
 * @param args - The command's arguments.
 * @param index - Which argument, from 0.
 * @param word - The word.
 */
function readValue(name: string, args: readonly cogs_native.DebugArgument[], index: number, word: string): unknown {
    switch (args[index]?.type) {
        case "int":
            return math.tointeger(tonumber(word) ?? 0.5); // which is no whole number
        case "number":
            return tonumber(word);
        case "bool":
            return word === "on" || word === "true" ? true : word === "off" || word === "false" ? false : undefined;
        case "choice":
            return choicesOf(name, index, word).includes(word) ? word : undefined;
        default:
            return word;
    }
}

/**
 * Prints what is wrong with a line, then the command's usage.
 *
 * @param name - The command's name.
 * @param command - The command.
 * @param problem - What is wrong.
 */
function refuse(name: string, command: FakeCommand, problem: string): void {
    const names = command.args.map((argument) => (argument.optional === true ? `[${argument.name}]` : `<${argument.name}>`));
    printed.push(`${name}: ${problem}`, `usage: ${[name, ...names].join(" ")}`);
}

/**
 * Parses and runs a line.
 *
 * @param line - The line.
 */
function runLine(line: string): void {
    const [name = "", ...words] = splitWords(line);
    const command = commands.get(name);
    if (command === undefined) {
        printed.push(`there is no command '${name}'; try list`);
        return;
    }
    const values: unknown[] = [];
    for (const [index, argument] of command.args.entries()) {
        const word = argument.type === "rest" ? words.splice(index).join(" ") : words[index];
        if (word === undefined || word === "") {
            if (argument.optional !== true) {
                refuse(name, command, `<${argument.name}> is missing`);
                return;
            }
            break;
        }
        const value = readValue(name, command.args, index, word);
        if (value === undefined) {
            refuse(name, command, `'${word}' is not a value of <${argument.name}>`);
            return;
        }
        values.push(value);
    }
    if (words.length > command.args.length) {
        refuse(name, command, `unexpected '${words.slice(command.args.length).join(" ")}'`);
        return;
    }
    entryFunction?.("run", name, ...values);
}

const fakeConsole: FakeConsole = {
    commands,
    run: (line) => {
        printed = [];
        runLine(line);
        return printed;
    },
    complete: (line) => {
        const words = splitWords(line);
        const typed = line.endsWith(" ") ? "" : (words.pop() ?? "");
        const [name = "", ...before] = words;
        if (commands.get(name)?.args[before.length]?.type !== "choice") {
            return [];
        }
        return choicesOf(name, before.length, typed).filter((choice) => choice.toLowerCase().startsWith(typed.toLowerCase()));
    },
};

const fakes: Pick<typeof cogs_native, "debug_connect" | "debug_define_command" | "debug_print"> = {
    debug_connect: (entry) => {
        entryFunction = entry;
    },
    debug_define_command: (name, help, tier, args) => {
        if (commands.has(name)) {
            error(`cannot define the command '${name}': there is already one of that name`, 2);
        }
        commands.set(name, { help, tier, args });
    },
    debug_print: (text) => {
        printed.push(...text.split("\n"));
    },
};
Object.assign(cogs_native, fakes);

export { fakeConsole };
export type { FakeCommand, FakeConsole };
