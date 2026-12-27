// The crashing game's bundle for `cogs_headless replay`.

import { replayFile } from "@cogs/engine";

import { counterGame } from "./rules/counter";

/**
 * Plays a saved file back.
 *
 * @param text - The file's text.
 * @param expectFixed - Whether a report's failing action must now be accepted.
 */
function runReplay(text: string, expectFixed: boolean): string | boolean {
    return replayFile(counterGame, text, { version: "1.2.0", expectFixed });
}

export { runReplay };
