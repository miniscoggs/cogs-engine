// What other parts of a bundle may ask of startGame without the game's entry file knowing of them.
// They must set these before startGame runs, so the entry imports them first.

import type { GameAction, GameExtension } from "../rules";
import type { AppGame } from "./start";

/** A running game of any kind, as a hook gets it. */
type AppHooksGame = AppGame<unknown, GameAction, unknown, unknown, unknown>;

/** What startGame consults; all of it is empty in a bundle where nothing sets it. */
interface AppHooks {
    /** Added to the game's own extensions, by prefix, before anything is applied to its state. */
    extensions: Record<string, GameExtension<unknown, unknown>>;
    /** Chooses a new game's seed over the one configured; nothing leaves it as it was. */
    seed?: (this: void) => number | undefined;
    /** Gives the app store's first state, laid over its initial one; not asked when a hot reload carries one. */
    appState?: (this: void) => unknown;
    /**
     * Runs the frame's ticks, with AppGame.tick, in place of the one for each of the batch's that a
     * real-time game gets; called once a frame, after input, in a turn-based game too.
     */
    drive?: (this: void, app: AppHooksGame, batch: cogs_native.FrameBatch) => void;
    /**
     * Whether what the player does reaches the game now. While it answers false, actions, pointers and
     * what they do to the UI are dropped, the end of a press included, and no action counts as held.
     */
    inputOpen?: (this: void) => boolean;
    /** Called with the game once it exists, before its start hook and its first scene. */
    started: ((this: void, app: AppHooksGame) => void)[];
}

const appHooks: AppHooks = { extensions: {}, started: [] };

/** Returns whether the player's input reaches the game now. */
function inputOpen(): boolean {
    return appHooks.inputOpen?.() ?? true;
}

export { appHooks, inputOpen };
export type { AppHooks, AppHooksGame };
