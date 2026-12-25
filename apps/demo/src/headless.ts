// Cog Catcher's bundle for `cogs_headless replay`: plays back a replay or a report with the rules alone.

import { replayFile } from "@cogs/engine";

import { cogCatcherGame } from "./rules/cog_catcher";

/**
 * Plays a saved file back.
 *
 * @param text - The file's text.
 * @param expectFixed - Whether a report's failing action must now be accepted.
 * @returns The final state as text for a replay, whether it passed for a report.
 */
function runReplay(text: string, expectFixed: boolean): string | boolean {
    return replayFile(cogCatcherGame, text, { expectFixed });
}

export { runReplay };
