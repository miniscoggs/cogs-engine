// Replays: a seed plus the timestamped action log, played back through a fresh GameHost.

import type { Game, GameAction } from "../rules";
import { GameHost } from "./host";
import type { GameFailure, GameLoggedAction, GameReplay, GameStampedEvent } from "./host";
import { parsePlain, serialisePlain } from "./plain_text";

/** Options for {@link runReplay}. */
interface GameReplayOptions {
    /**
     * Stop at the first action apply rejects, instead of skipping it and going on. A rejected tick
     * always stops the replay: it is rolled back and would be rejected again, so the clock cannot
     * pass it.
     */
    stopAtRejection?: boolean;
}

/** What a replay ended with. */
interface GameReplayResult<State, Action, Event> {
    state: State;
    events: GameStampedEvent<Event>[];
    /** Every action or tick apply threw on; each was rolled back. */
    rejections: GameFailure<Action>[];
    /** Whether it stopped early: at a rejected tick, or at a rejected action with stopAtRejection. */
    stopped: boolean;
}

/**
 * Yields what a recording does, in order: each logged action after the ticks before it, then the
 * remaining ticks. Everything that plays a recording follows this.
 *
 * @param replay - The recording.
 * @param from - Where to begin, eg a host that has played some of it: ticks run and actions applied.
 */
function* replaySteps<Action>(
    replay: GameReplay<Action>,
    from: { ticks: number; actions: number } = { ticks: 0, actions: 0 },
): Generator<GameLoggedAction<Action> | "tick", void, undefined> {
    let ticks = from.ticks;
    for (const entry of replay.actions.slice(from.actions)) {
        for (; ticks < (entry.tick ?? 0); ticks++) {
            yield "tick";
        }
        yield entry;
    }
    for (; ticks < (replay.ticks ?? 0); ticks++) {
        yield "tick";
    }
}

/**
 * Plays a recording back through a fresh host: the same seed, then each logged action after the
 * ticks before it, then the remaining ticks. A rejected action is skipped unless stopAtRejection
 * is set; a rejected tick ends the replay there. Raises an error when the recording's stateVersion
 * is not the game's.
 *
 * @param game - The game the replay was recorded with.
 * @param replay - The recording, eg from GameHost.toReplay or {@link parseReplay}.
 * @param options - See {@link GameReplayOptions}.
 * @returns The final state, every event in order and any rejections.
 *
 * @example
 * ```ts
 * import { runReplay } from "@cogs/engine";
 *
 * const { state } = runReplay(countGame, host.toReplay());
 * ```
 */
function runReplay<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    replay: GameReplay<Action>,
    options: GameReplayOptions = {},
): GameReplayResult<State, Action, Event> {
    if (replay.stateVersion !== game.stateVersion) {
        error(`runReplay: the replay has stateVersion ${replay.stateVersion}, the game ${game.stateVersion}`, 2);
    }
    return playReplay(game, replay, options).result;
}

/**
 * Plays a recording back through a fresh host, as {@link runReplay} does, whatever its
 * stateVersion, and returns the host too so play can carry on from where the replay ended.
 *
 * @param game - The game to play the actions through.
 * @param replay - The recording.
 * @param options - See {@link GameReplayOptions}.
 */
function playReplay<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    replay: GameReplay<Action>,
    options: GameReplayOptions = {},
): { host: GameHost<State, Action, Event, Observation, Player>; result: GameReplayResult<State, Action, Event> } {
    const host = new GameHost(game, replay.seed);
    const result: GameReplayResult<State, Action, Event> = {
        state: host.state,
        events: [],
        rejections: [],
        stopped: false,
    };
    for (const step of replaySteps(replay)) {
        const outcome = step === "tick" ? host.tick() : host.dispatch(step.action, step.playTime);
        if (outcome.ok) {
            result.events.push(...outcome.events);
            continue;
        }
        result.rejections.push(outcome.failure);
        // a tick rolled back did not count: running it again would loop for ever
        if (step === "tick" || options.stopAtRejection === true) {
            result.stopped = true;
            break;
        }
    }
    result.state = host.state;
    return { host, result };
}

/**
 * Parses a replay saved as JSON text ({@link serialiseReplay}), checking its shape.
 *
 * @param text - The saved replay.
 *
 * @example
 * ```ts
 * import { parseReplay } from "@cogs/engine";
 *
 * const replay = parseReplay<CountAction>(text);
 * ```
 */
function parseReplay<Action extends GameAction>(text: string): GameReplay<Action> {
    const parsed = parsePlain(text);
    const replay = parsed as Partial<GameReplay<Action>>;
    if (type(parsed) !== "table" || typeof replay.seed !== "number" ||
        typeof replay.stateVersion !== "number" || type(replay.actions) !== "table") {
        error("parseReplay: a replay needs seed, stateVersion and actions", 2);
    }
    return replay as GameReplay<Action>;
}

/**
 * Serialises a replay to deterministic JSON text, for {@link parseReplay}.
 *
 * @param replay - The recording, eg from GameHost.toReplay.
 *
 * @example
 * ```ts
 * import { serialiseReplay } from "@cogs/engine";
 *
 * const text = serialiseReplay(host.toReplay());
 * ```
 */
function serialiseReplay<Action>(replay: GameReplay<Action>): string {
    return serialisePlain(replay, "replay");
}

/**
 * Plays a replay saved as JSON text and returns the final state as deterministic JSON text: what
 * a game bundle's runReplay export returns to `cogs_headless replay`, which prints its hash.
 * Rejections are logged; the replay goes on past a rejected action and ends at a rejected tick.
 *
 * @param game - The game the replay was recorded with.
 * @param text - The saved replay.
 *
 * @example
 * ```ts
 * import { replayStateText } from "@cogs/engine";
 *
 * function runReplay(text: string): string {
 *     return replayStateText(countGame, text);
 * }
 *
 * export { runReplay };
 * ```
 */
function replayStateText<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    text: string,
): string {
    const result = runReplay(game, parseReplay<Action>(text));
    for (const rejection of result.rejections) {
        print(`replay: rejected ${rejection.action.type}: ${rejection.error}`);
    }
    return serialisePlain(result.state, "state");
}

export { parseReplay, playReplay, replayStateText, replaySteps, runReplay, serialiseReplay };
export type { GameReplayOptions, GameReplayResult };
