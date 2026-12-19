// The demo's bundle entry: the rules, for the headless runner's replays.

import { replayStateText } from "@cogs/engine";

import { cogCatcherGame } from "./rules/cog_catcher";

/**
 * Plays a saved Cog Catcher replay and returns its final state as text, for the runner to hash.
 *
 * @param text - The replay's JSON text.
 */
function runReplay(text: string): string {
    return replayStateText(cogCatcherGame, text);
}

export { runReplay };
