// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

// Console commands written in TypeScript. A game's debug entry imports the files that define its own
// before the game's entry; nothing else may, so a release build has none of them.

interface CommandArgumentBase {
    /** What the command's usage calls it, and its name in the values `run` is given. */
    readonly name: string;
    /** Whether it may be left out; only optional arguments may follow it. */
    readonly optional?: boolean;
}

/** An argument read by its type; "rest" takes what is left of the line, so it must be the last. */
interface CommandPlainArgument extends CommandArgumentBase {
    readonly type: "int" | "number" | "bool" | "text" | "key" | "rest";
}

/** An argument that is one of a fixed list. */
interface CommandListArgument extends CommandArgumentBase {
    readonly type: "choice";
    readonly choices: readonly string[];
}

/** An argument that is one of a list worked out each time, eg from the game's state. */
interface CommandLiveArgument extends CommandArgumentBase {
    readonly type: "choice";
    /** Returns the choices now: at least those that start with the prefix, in any case. */
    readonly complete: (this: void, prefix: string) => readonly string[];
}

/** One argument of a command. */
type CommandArgument = CommandPlainArgument | CommandListArgument | CommandLiveArgument;

/** The type of the value an argument gives; a key is its name as bindings write it, eg "F5". */
type CommandValue<Argument extends CommandArgument> = Argument extends { readonly choices: readonly (infer Choice)[] }
    ? Choice
    : Argument extends { readonly type: "int" | "number" }
      ? number
      : Argument extends { readonly type: "bool" }
        ? boolean
        : string;

/** The values of a command's arguments, by name; an optional one left out is undefined. */
type CommandValues<Args extends readonly CommandArgument[]> = {
    readonly [Argument in Args[number] as Argument["name"]]:
        | CommandValue<Argument>
        | (Argument extends { readonly optional: true } ? undefined : never);
};

/** Prints text to the console, one line or several. */
type CommandPrinter = (this: void, text: string) => void;

interface CommandDefinition<Args extends readonly CommandArgument[]> {
    /** What it is called by: one word that no other command has. */
    name: string;
    /** What it does, in one line. */
    help: string;
    /** "display" when it only shows something, "dev" when it may change the game. */
    tier: "display" | "dev";
    /** None by default. */
    args?: Args;
    /** Runs it. What it throws is reported as a script error, and the game carries on. */
    run: (this: void, args: CommandValues<Args>, out: CommandPrinter) => void;
}

/** A command as the engine calls it. */
interface DefinedCommand {
    args: readonly CommandArgument[];
    run: (this: void, values: Record<string, unknown>, out: CommandPrinter) => void;
}

const definedCommands = new Map<string, DefinedCommand>();

/**
 * Returns a command the engine asked for by name.
 *
 * @param name - The name.
 */
function definedCommand(name: string): DefinedCommand {
    const command = definedCommands.get(name);
    if (command === undefined) {
        throw new Error(`no script command is called '${name}'`);
    }
    return command;
}

/**
 * Runs a command with the values of the arguments given.
 *
 * @param name - The command's name.
 * @param values - The values, in the arguments' order.
 */
function runCommand(name: string, values: readonly unknown[]): void {
    const command = definedCommand(name);
    const named: Record<string, unknown> = {};
    command.args.forEach((argument, index) => {
        named[argument.name] = values[index];
    });
    command.run(named, (text) => {
        cogs_native.debug_print(text);
    });
}

/**
 * Returns the choices of a command's argument.
 *
 * @param name - The command's name.
 * @param index - Which argument, from 0.
 * @param prefix - What is typed of it.
 */
function completeCommand(name: string, index: number, prefix: string): readonly string[] {
    const argument = definedCommand(name).args[index];
    if (argument?.type !== "choice") {
        throw new Error(`argument ${tostring(index)} of '${name}' has no choices`);
    }
    return "choices" in argument ? argument.choices : argument.complete(prefix);
}

// a build without the library has none of these natives, whatever the typings say
if ((cogs_native as Partial<typeof cogs_native>).debug_connect === undefined) {
    throw new Error(
        "@cogs/engine/debug/commands needs the debug library `script` (cogs_debug_script): add it to the DEBUG " +
            "list of the app's cogs_add_scripted_app",
    );
}
cogs_native.debug_connect((request, command, ...values) => {
    if (request === "complete") {
        const [index, prefix] = values as [number, string];
        return completeCommand(command, index, prefix);
    }
    runCommand(command, values);
    return undefined;
});

/**
 * Adds a command to the debug console, which checks and completes its arguments. Call it while the
 * bundle loads, from a file the game's debug entry imports.
 *
 * @param definition - The command.
 *
 * @example
 * ```ts
 * import { defineCommand } from "@cogs/engine/debug/commands";
 *
 * defineCommand({
 *     name: "greet",
 *     help: "greets someone, once or more",
 *     tier: "display",
 *     args: [
 *         { name: "who", type: "choice", complete: () => session.names },
 *         { name: "times", type: "int", optional: true },
 *     ],
 *     run: ({ who, times }, out) => out(`hello ${who}`.repeat(times ?? 1)),
 * });
 * ```
 */
function defineCommand<const Args extends readonly CommandArgument[]>(definition: CommandDefinition<Args>): void {
    const { name, help, tier, run } = definition;
    const args: readonly CommandArgument[] = definition.args ?? [];
    cogs_native.debug_define_command(name, help, tier, args); // throws when it cannot be added
    // what the console parsed has the types the arguments say
    definedCommands.set(name, { args, run: run as DefinedCommand["run"] });
}

export { defineCommand };
export type {
    CommandArgument,
    CommandDefinition,
    CommandListArgument,
    CommandLiveArgument,
    CommandPlainArgument,
    CommandPrinter,
    CommandValue,
    CommandValues,
};
