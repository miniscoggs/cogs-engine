/** @noSelfInFile */

// The functions the engine's C++ side puts in the global table cogs_native. Only @cogs/engine
// calls them; games go through its public API.
declare namespace cogs_native {
    /** Writes one line to the engine's log. */
    function log(message: string): void;

    /**
     * Calls fn protected. Returns nothing when it returns, else the error's message, a newline and
     * its traceback, with bundle lines mapped to TypeScript files. Does not log.
     */
    function guard(fn: () => void): string | undefined;
}
