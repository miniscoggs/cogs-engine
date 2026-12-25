// The failing game's bundle for `cogs_headless replay`: its rules still throw.

import { replayFile } from "@cogs/engine";

import { faultyGame } from "./rules/faulty";

/**
 * Plays a saved file back.
 *
 * @param text - The file's text.
 * @param expectFixed - Whether a report's failing action must now be accepted.
 */
function runReplay(text: string, expectFixed: boolean): string | boolean {
    return replayFile(faultyGame, text, { expectFixed });
}

export { runReplay };
