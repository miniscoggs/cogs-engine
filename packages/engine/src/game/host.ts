// GameHost: runs one game. It applies actions and ticks, stamps the events they return, keeps the
// action log a replay needs, and rolls state back when apply throws.

import type { Game, GameAction, GameTickAction } from "../rules";
import { clonePlain } from "./plain_data";

/** An event as the host hands it out: the game's event, numbered, with its tick in real time. */
interface GameStampedEvent<Event> {
    /** Counts every event this host has handed out, from 1. */
    sequence: number;
    /** The number of ticks run before the event; absent for a turn-based game. */
    tick?: number;
    event: Event;
}

/** One dispatched action in the log; ticks are not logged, a replay runs them from the counts. */
interface GameLoggedAction<Action> {
    action: Action;
    /** Ticks run before it was applied; absent for a turn-based game. */
    tick?: number;
    /** The play time it was dispatched at, in seconds. */
    playTime: number;
}

/** Why an action or tick was rolled back; the state is as it was before it. */
interface GameFailure<Action> {
    error: string;
    /** Where apply threw, with TypeScript files and lines. */
    traceback: string;
    action: Action | GameTickAction;
    seed: number;
    /** Ticks run before it; absent for a turn-based game. */
    tick?: number;
}

/** What {@link GameHost.dispatch} and {@link GameHost.tick} return. */
type GameStepResult<Action, Event> =
    | { ok: true; events: GameStampedEvent<Event>[] }
    | { ok: false; failure: GameFailure<Action> };

/** A recorded game: everything needed to play it again to the same state. */
interface GameReplay<Action> {
    seed: number;
    stateVersion: number;
    /** Ticks run by the end of the recording; absent for a turn-based game. */
    ticks?: number;
    actions: GameLoggedAction<Action>[];
}

/** A host's whole progress as plain data, for {@link GameHost.resume}, eg across a hot reload. */
interface GameHostSaved<State, Action> {
    seed: number;
    stateVersion: number;
    state: State;
    /** Ticks run; 0 for a turn-based game. */
    ticks: number;
    /** The last event's sequence number. */
    sequence: number;
    actions: GameLoggedAction<Action>[];
}

/** Options for a {@link GameHost}. */
interface GameHostOptions {
    /** Real time only: ticks between snapshots, the furthest a rollback re-applies. One second's worth by default. */
    snapshotInterval?: number;
}

/** The state a host can roll back to, and where in the log it was taken. */
interface GameSnapshot<State> {
    state: State;
    tick: number;
    logLength: number;
}

const TICK_ACTION: GameTickAction = { type: "tick" };

const ERROR_PREFIX = "Error: "; // how a plain Error's text starts

/**
 * Runs one game: owns its state, applies dispatched actions (and, for a real-time game, a tick per
 * fixed step), stamps the events they return and logs the actions for replay. When apply throws
 * the state is restored to what it was before the action and a failure is returned instead.
 *
 * Turn-based games are snapshotted before every action. Real-time games are snapshotted every
 * snapshotInterval ticks; a failure restores the snapshot and re-applies the ticks and logged
 * actions since it. Snapshots also check the state is plain data.
 *
 * @example
 * ```ts
 * import { GameHost } from "@cogs/engine";
 *
 * const host = new GameHost(countGame, 7);
 * const result = host.dispatch({ type: "add", amount: 2 }, 0.5);
 * if (result.ok) {
 *     for (const stamped of result.events) {
 *         log(stamped.event.type);
 *     }
 * }
 * ```
 */
class GameHost<State, Action extends GameAction, Event, Observation = State, Player = number> {
    readonly game: Game<State, Action, Event, Observation, Player>;
    readonly seed: number;
    private currentState: State;
    private tickCount = 0;
    private lastSequence = 0;
    private readonly actionLog: GameLoggedAction<Action>[] = [];
    private readonly snapshotInterval: number;
    private snapshot: GameSnapshot<State>;

    /**
     * Starts a game from its initial state for a seed.
     *
     * @param game - The game, from defineGame.
     * @param seed - Passed to the game's initial(seed); a replay needs the same one.
     * @param options - See {@link GameHostOptions}.
     */
    constructor(game: Game<State, Action, Event, Observation, Player>, seed: number, options: GameHostOptions = {}) {
        this.game = game;
        this.seed = seed;
        this.currentState = game.initial(seed);
        this.snapshotInterval = options.snapshotInterval ?? game.tickRate ?? 1;
        if (Math.floor(this.snapshotInterval) !== this.snapshotInterval || this.snapshotInterval < 1) {
            error("GameHost: snapshotInterval must be a whole number of ticks", 2);
        }
        this.snapshot = { state: clonePlain(this.currentState, "state"), tick: 0, logLength: 0 };
    }

    /**
     * Makes a host that carries on from a saved one, as if it had never stopped: the same state,
     * ticks, event numbering and action log. The saved stateVersion must be the game's.
     *
     * @param game - The game, which may be a newer version of the saved one's code.
     * @param saved - From {@link GameHost.save}.
     * @param options - See {@link GameHostOptions}.
     *
     * @example
     * ```ts
     * import { GameHost } from "@cogs/engine";
     *
     * const resumed = GameHost.resume(countGame, host.save());
     * ```
     */
    static resume<State, Action extends GameAction, Event, Observation, Player>(
        game: Game<State, Action, Event, Observation, Player>,
        saved: GameHostSaved<State, Action>,
        options: GameHostOptions = {},
    ): GameHost<State, Action, Event, Observation, Player> {
        if (saved.stateVersion !== game.stateVersion) {
            error(`GameHost.resume: the saved game has stateVersion ${saved.stateVersion}, the game ${game.stateVersion}`, 2);
        }
        const host = new GameHost(game, saved.seed, options);
        host.currentState = clonePlain(saved.state, "state");
        host.tickCount = saved.ticks;
        host.lastSequence = saved.sequence;
        host.actionLog.push(...clonePlain(saved.actions, "log"));
        host.snapshot = { state: clonePlain(host.currentState, "state"), tick: host.tickCount, logLength: host.actionLog.length };
        return host;
    }

    /** The current state. Read it; change it only through dispatch and tick. */
    get state(): State {
        return this.currentState;
    }

    /** Ticks run so far; always 0 for a turn-based game. */
    get ticks(): number {
        return this.tickCount;
    }

    /** Whether the game has a clock (a tickRate). */
    get realTime(): boolean {
        return this.game.tickRate !== undefined;
    }

    /** The actions applied so far, oldest first. */
    get log(): readonly GameLoggedAction<Action>[] {
        return this.actionLog;
    }

    /**
     * Applies one action. On success it is logged and its events are returned, stamped; when apply
     * throws, the state is restored and a failure is returned. A tick action cannot be dispatched:
     * call {@link GameHost.tick}.
     *
     * @param action - The action.
     * @param playTime - The play time in seconds, recorded in the log.
     */
    dispatch(action: Action, playTime: number): GameStepResult<Action, Event> {
        if (action.type === "tick") {
            error("GameHost.dispatch: ticks come from GameHost.tick", 2);
        }
        const logged = clonePlain(action, "action"); // before apply, which may change it
        const result = this.step(action);
        if (result.ok) {
            const entry: GameLoggedAction<Action> = { action: logged, playTime };
            if (this.realTime) {
                entry.tick = this.tickCount;
            }
            this.actionLog.push(entry);
        }
        return result;
    }

    /**
     * Runs one fixed step of a real-time game: applies { type: "tick" } and returns its events.
     * A failed tick is rolled back and does not count.
     */
    tick(): GameStepResult<Action, Event> {
        if (!this.realTime) {
            error("GameHost.tick: a turn-based game has no clock", 2);
        }
        const result = this.step(TICK_ACTION);
        if (result.ok) {
            this.tickCount++;
            if (this.tickCount % this.snapshotInterval === 0) {
                this.snapshot = {
                    state: clonePlain(this.currentState, "state"),
                    tick: this.tickCount,
                    logLength: this.actionLog.length,
                };
            }
        }
        return result;
    }

    /** Returns the recording so far, which replays to the current state. */
    toReplay(): GameReplay<Action> {
        const replay: GameReplay<Action> = {
            seed: this.seed,
            stateVersion: this.game.stateVersion,
            actions: clonePlain(this.actionLog, "log"),
        };
        if (this.realTime) {
            replay.ticks = this.tickCount;
        }
        return replay;
    }

    /** Returns the host's whole progress as plain data, for {@link GameHost.resume}. */
    save(): GameHostSaved<State, Action> {
        return {
            seed: this.seed,
            stateVersion: this.game.stateVersion,
            state: clonePlain(this.currentState, "state"),
            ticks: this.tickCount,
            sequence: this.lastSequence,
            actions: clonePlain(this.actionLog, "log"),
        };
    }

    /**
     * Goes back to the last snapshot, forgetting the actions and ticks since: the state before the
     * last action, or in real time the state up to snapshotInterval ticks ago. Events already handed
     * out stay counted.
     */
    rollBack(): void {
        const { state, tick, logLength } = this.snapshot;
        this.currentState = clonePlain(state, "state");
        this.tickCount = tick;
        this.actionLog.splice(logLength);
    }

    /**
     * Applies an action or a tick with rollback, and stamps its events.
     *
     * @param action - The action, or the tick action.
     */
    private step(action: Action | GameTickAction): GameStepResult<Action, Event> {
        const before = this.realTime ? undefined : clonePlain(this.currentState, "state");
        let returned: Event[] = [];
        const [message, traceback] = cogs_native.guard(() => {
            returned = this.apply(this.currentState, action);
        });
        if (message !== undefined) {
            this.currentState = before ?? this.rebuildFromSnapshot();
            const text = message.startsWith(ERROR_PREFIX) ? message.substring(ERROR_PREFIX.length) : message;
            const failure: GameFailure<Action> = { error: text, traceback: traceback ?? "", action, seed: this.seed };
            if (this.realTime) {
                failure.tick = this.tickCount;
            }
            return { ok: false, failure };
        }
        if (before !== undefined) {
            this.snapshot = { state: before, tick: 0, logLength: this.actionLog.length };
        }
        const events: GameStampedEvent<Event>[] = [];
        for (const event of returned) {
            this.lastSequence++;
            const stamped: GameStampedEvent<Event> = { sequence: this.lastSequence, event };
            if (this.realTime) {
                stamped.tick = this.tickCount;
            }
            events.push(stamped);
        }
        return { ok: true, events };
    }

    /**
     * Calls the game's apply with an action or a tick, which a real-time game's actions include.
     *
     * @param state - The state, changed in place.
     * @param action - The action or the tick action.
     */
    private apply(state: State, action: Action | GameTickAction): Event[] {
        return this.game.apply(state, action as Action);
    }

    /**
     * Returns the state as it was before the failed step: a copy of the snapshot with the ticks and
     * logged actions since it applied again, their events dropped.
     */
    private rebuildFromSnapshot(): State {
        const state = clonePlain(this.snapshot.state, "state");
        let tick = this.snapshot.tick;
        const runTicksTo = (target: number): void => {
            for (; tick < target; tick++) {
                this.apply(state, TICK_ACTION);
            }
        };
        for (let index = this.snapshot.logLength; index < this.actionLog.length; index++) {
            const entry = this.actionLog[index] as GameLoggedAction<Action>;
            runTicksTo(entry.tick ?? tick);
            this.apply(state, entry.action);
        }
        runTicksTo(this.tickCount);
        return state;
    }
}

export { GameHost };
export type { GameFailure, GameHostOptions, GameHostSaved, GameLoggedAction, GameReplay, GameStampedEvent, GameStepResult };
