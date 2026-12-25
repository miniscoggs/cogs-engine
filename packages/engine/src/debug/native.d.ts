/** @noSelfInFile */

// The functions the script bridge (engine/debug/script) adds to cogs_native in a debug build.
// engine/debug/script reads the function names from this file as engine/game does from
// ../native.d.ts, so keep one declaration per line in the form `function name(`.
declare namespace cogs_native {
    /** Whether something only shows the game or may change it. */
    type DebugTier = "display" | "dev";

    /**
     * What a command's argument takes: a whole number, any number, on or off, one word (or several in
     * double quotes), one of a list, a key by name, or the rest of the line.
     */
    type DebugArgumentType = "int" | "number" | "bool" | "text" | "choice" | "key" | "rest";

    interface DebugArgument {
        name: string;
        type: DebugArgumentType;
        /** Only optional arguments may follow one. */
        optional?: boolean;
    }

    /**
     * What the engine calls, protected: "run" with a command's name and the value of each argument
     * given, or "complete" with its name, the index of a choice argument (from 0) and what is typed
     * of it, which returns the choices.
     */
    type DebugEntry = (request: "run" | "complete", command: string, ...values: unknown[]) => readonly string[] | undefined;

    /** Gives the engine the function to call; the last one given counts. */
    function debug_connect(entry: DebugEntry): void;
    /** Adds a command to the console; a script error when its name is taken or it is malformed. */
    function debug_define_command(name: string, help: string, tier: DebugTier, args: readonly DebugArgument[]): void;
    /** Prints text to the console and the log. */
    function debug_print(text: string): void;
}
