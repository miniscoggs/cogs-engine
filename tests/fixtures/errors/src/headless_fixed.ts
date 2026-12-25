// The failing game for `cogs_headless replay` as it would be once fixed: its rules refuse nothing.

import { replayFile } from "@cogs/engine";

import { faultyGame } from "./rules/faulty";
import type { FaultyAction, FaultyState } from "./rules/faulty";

const fixedGame: typeof faultyGame = {
    ...faultyGame,
    apply: (state: FaultyState, action: FaultyAction): never[] => (action.type === "refuse" ? [] : faultyGame.apply(state, action)),
};

/**
 * Plays a saved file back.
 *
 * @param text - The file's text.
 * @param expectFixed - Whether a report's failing action must now be accepted.
 */
function runReplay(text: string, expectFixed: boolean): string | boolean {
    return replayFile(fixedGame, text, { expectFixed });
}

export { runReplay };
