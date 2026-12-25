// Working out a game's state again: from a snapshot, the ticks and logged actions after it are
// applied once more. A rollback and going back to an earlier point of a recording both use it.

import type { Game, GameAction, GameTickAction } from "../rules";
import type { GameHostSaved, GameLoggedAction, GameReplay } from "./host";
import { clonePlain } from "./plain_data";

/** A game's state at one point, and where in its recording that is, from GameHost.takeSnapshot. */
interface GameSnapshot<State> {
    state: State;
    /** Ticks run; 0 for a turn-based game. */
    ticks: number;
    /** How many of the logged actions had been applied. */
    logLength: number;
    /** The last event's sequence number. */
    sequence: number;
}

const TICK_ACTION: GameTickAction = { type: "tick" };

/**
 * Returns the prefix of an extension action's type, eg "cheat" for "cheat.win"; nothing for a
 * game's own action.
 *
 * @param action - The action.
 */
function extensionPrefix(action: GameAction): string | undefined {
    const dot = action.type.indexOf(".");
    return dot < 0 ? undefined : action.type.substring(0, dot);
}

/**
 * Applies an action or a tick to a state in place: through the game's own apply, or for an
 * extension action the function the game has for its prefix. Throws when it has none.
 *
 * @param game - The game.
 * @param state - The state, changed in place.
 * @param action - The action or the tick action.
 * @returns The events it caused.
 */
function applyAction<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    state: State,
    action: Action | GameTickAction,
): Event[] {
    const prefix = extensionPrefix(action);
    if (prefix === undefined) {
        return game.apply(state, action as Action); // a real-time game's actions include the tick
    }
    const extension = game.extensions[prefix];
    if (extension === undefined) {
        throw new Error(`unknown action ${action.type}: the game has no "${prefix}" extension`);
    }
    return extension(state, action);
}

/**
 * Applies the ticks and logged actions after a snapshot again, up to a position, their events
 * dropped but counted. The snapshot and the log are left as they are.
 *
 * @param game - The game.
 * @param from - Where to start.
 * @param log - The whole action log the snapshot belongs to.
 * @param position - Where to stop: the ticks run, every action logged at that tick included, or for
 *     a turn-based game the number of actions applied.
 */
function rebuildFrom<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    from: GameSnapshot<State>,
    log: readonly GameLoggedAction<Action>[],
    position: number,
): GameSnapshot<State> {
    const realTime = game.tickRate !== undefined;
    const reached: GameSnapshot<State> = { ...from, state: clonePlain(from.state, "state") };
    const run = (action: Action | GameTickAction): void => {
        reached.sequence += applyAction(game, reached.state, action).length;
    };
    const runTicksTo = (target: number): void => {
        for (; reached.ticks < target; reached.ticks++) {
            run(TICK_ACTION);
        }
    };
    while (reached.logLength < log.length) {
        const entry = log[reached.logLength] as GameLoggedAction<Action>;
        const tick = entry.tick ?? reached.ticks;
        if ((realTime ? tick : reached.logLength + 1) > position) {
            break;
        }
        if (realTime) {
            runTicksTo(tick);
        }
        run(clonePlain(entry.action, "action")); // apply may change it, or keep it in the state
        reached.logLength++;
    }
    if (realTime) {
        runTicksTo(position);
    }
    return reached;
}

/**
 * Works out a recorded game as it was at an earlier point, for GameHost.restore. In real time the
 * position is a number of ticks, and every action logged at that tick has been applied; in a
 * turn-based game it is a number of actions. One past the recording's end gives its end.
 *
 * @param game - The game.
 * @param replay - The recording the snapshot was taken in, from GameHost.toReplay.
 * @param from - A snapshot at or before the position; nearer ones are quicker.
 * @param position - The point to go to.
 *
 * @example
 * ```ts
 * import { savedAt } from "@cogs/engine";
 *
 * const start = host.takeSnapshot();
 * // ... a while later, go back to just after the tenth tick
 * host.restore(savedAt(host.game, host.toReplay(), start, 10));
 * ```
 */
function savedAt<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    replay: GameReplay<Action>,
    from: GameSnapshot<State>,
    position: number,
): GameHostSaved<State, Action> {
    if (position < (game.tickRate === undefined ? from.logLength : from.ticks)) {
        error(`savedAt: the snapshot was taken after position ${position}`, 2);
    }
    const { logLength, ...reached } = rebuildFrom(game, from, replay.actions, Math.min(position, replay.ticks ?? position));
    return {
        ...reached,
        seed: replay.seed,
        stateVersion: replay.stateVersion,
        actions: replay.actions.slice(0, logLength),
    };
}

export { applyAction, extensionPrefix, rebuildFrom, savedAt, TICK_ACTION };
export type { GameSnapshot };
