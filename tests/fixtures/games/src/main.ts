// The fixture games' bundle for `cogs_headless replay`: a replay of the real-time runner game.

import { replayFile } from "@cogs/engine";

import { runnerGame } from "./rules/runner";

/**
 * Plays a saved runner replay and returns its final state as text, for the runner to hash.
 *
 * @param text - The replay's JSON text.
 */
function runReplay(text: string): string | boolean {
    return replayFile(runnerGame, text);
}

export { runReplay };
