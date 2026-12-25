/** @noSelfInFile */

// The functions the write tools (engine/debug/tools) add to cogs_native. The library reads the
// function names from this file as engine/game does from ../../native.d.ts, so keep one declaration
// per line in the form `function name(`.
declare namespace cogs_native {
    /** True; that it is there says the app was built with the write tools. */
    function tools_linked(): boolean;
}
