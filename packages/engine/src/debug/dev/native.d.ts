/** @noSelfInFile */

// The functions the developer tools (engine/dev) add to cogs_native. engine/dev reads the function
// names from this file as engine/game does from ../../native.d.ts, so keep one declaration per line
// in the form `function name(`.
declare namespace cogs_native {
    /** The text of the report `--replay` named, for every script loaded; nothing without one. */
    function dev_replay_text(): string | undefined;
    /** Notes in the app's exit report how the replay ended. */
    function dev_replay_finished(matches: boolean): void;
}
