/** @noSelfInFile */

// The functions the engine's C++ side puts in the global table cogs_native. Only @cogs/engine
// calls them; games go through its public API.
declare namespace cogs_native {
    /** Writes one line to the engine's log. */
    function log(message: string): void;
}
