// GameHost: runs one game. It applies actions and ticks, stamps the events they return, keeps the
// action log a replay needs, and rolls state back when apply throws.

import { guarded } from "../errors/guarded";
import type { Game, GameAction, GameTickAction } from "../rules";
import { clonePlain } from "./plain_data";
import { applyAction, extensionPrefix, rebuildFrom, TICK_ACTION } from "./rebuild";
import type { GameSnapshot } from "./rebuild";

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
    /** How many actions had been logged before it. */
    logLength: number;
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
    /** Set when an action needs one of the game's extensions, which not every build has. */
    devOnly?: boolean;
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

/**
 * What {@link GameHost.listen} calls. Everything passed is a copy, so events must be plain data
 * while anything listens.
 */
interface GameHostListener<Action, Event> {
    /** Called with each accepted action as logged, and its events. */
    accepted?: (this: void, entry: GameLoggedAction<Action>, events: GameStampedEvent<Event>[]) => void;
    /** Called with each action or tick that was rolled back. */
    rejected?: (this: void, failure: GameFailure<Action>) => void;
    /** Called after each tick, with the number run so far and the tick's events. */
    ticked?: (this: void, ticks: number, events: GameStampedEvent<Event>[]) => void;
}

/**
 * What {@link GameHost.record} calls, to keep a copy of the recording as it grows. Unlike a listener it
 * gets no events, and what it is passed is the host's own: read it and keep none of it.
 */
interface GameHostRecorder<State, Action> {
    /** Called at once, and when the recording was replaced or cut short: this is all of it. */
    began: (this: void, replay: GameReplay<Action>, snapshot: GameSnapshot<State>) => void;
    /** Called with each accepted action. */
    logged: (this: void, entry: GameLoggedAction<Action>) => void;
    /** Called after each tick, with the number run so far. */
    ticked: (this: void, ticks: number) => void;
    /** Called when a snapshot takes the last one's place. */
    snapshotTaken: (this: void, snapshot: GameSnapshot<State>) => void;
}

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
 * An action whose type has a dotted prefix, eg "cheat.win", is applied by the game's extension of
 * that name and logged like any other; it is rejected when the game has none.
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
    private currentSeed: number;
    private currentState: State;
    private tickCount = 0;
    private lastSequence = 0;
    private readonly actionLog: GameLoggedAction<Action>[] = [];
    private readonly listeners: GameHostListener<Action, Event>[] = [];
    private recorder: GameHostRecorder<State, Action> | undefined;
    private notifying = false;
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
        this.currentSeed = seed;
        this.currentState = game.initial(seed);
        this.snapshotInterval = options.snapshotInterval ?? game.tickRate ?? 1;
        if (Math.floor(this.snapshotInterval) !== this.snapshotInterval || this.snapshotInterval < 1) {
            error("GameHost: snapshotInterval must be a whole number of ticks", 2);
        }
        this.snapshot = this.takeSnapshot();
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
        const host = new GameHost(game, saved.seed, options);
        host.restore(saved);
        return host;
    }

    /** What the game started from; {@link GameHost.restore} may change it. */
    get seed(): number {
        return this.currentSeed;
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
        this.refuseListeners("dispatch");
        if (action.type === "tick") {
            error("GameHost.dispatch: ticks come from GameHost.tick", 2);
        }
        const logged = clonePlain(action, "action"); // before apply, which may change it
        const result = this.step(action, logged);
        if (result.ok) {
            const entry: GameLoggedAction<Action> = { action: logged, playTime };
            if (this.realTime) {
                entry.tick = this.tickCount;
            }
            this.actionLog.push(entry);
            this.recorder?.logged(entry);
            this.notify((listener) => {
                listener.accepted?.(clonePlain(entry, "entry"), copyEvents(result.events));
            });
        }
        return result;
    }

    /**
     * Runs one fixed step of a real-time game: applies { type: "tick" } and returns its events.
     * A failed tick is rolled back and does not count.
     */
    tick(): GameStepResult<Action, Event> {
        this.refuseListeners("tick");
        if (!this.realTime) {
            error("GameHost.tick: a turn-based game has no clock", 2);
        }
        const result = this.step(TICK_ACTION, TICK_ACTION);
        if (result.ok) {
            this.tickCount++;
            this.recorder?.ticked(this.tickCount);
            if (this.tickCount % this.snapshotInterval === 0) {
                this.replaceSnapshot(this.takeSnapshot());
            }
            this.notify((listener) => {
                listener.ticked?.(this.tickCount, copyEvents(result.events));
            });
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
        if (this.actionLog.some((entry) => extensionPrefix(entry.action) !== undefined)) {
            replay.devOnly = true;
        }
        return replay;
    }

    /** Returns the host's whole progress as plain data, for {@link GameHost.resume} and {@link GameHost.restore}. */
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

    /** Returns a copy of the state and where in the recording it is, for savedAt to start from. */
    takeSnapshot(): GameSnapshot<State> {
        return {
            state: clonePlain(this.currentState, "state"),
            ticks: this.tickCount,
            logLength: this.actionLog.length,
            sequence: this.lastSequence,
        };
    }

    /**
     * Replaces the seed, state, ticks, event numbering and action log with a saved host's, keeping
     * this host and whoever listens to it. The saved stateVersion must be the game's. Whatever draws
     * the state has to follow by itself.
     *
     * @param saved - From {@link GameHost.save} or savedAt.
     */
    restore(saved: GameHostSaved<State, Action>): void {
        this.refuseListeners("restore");
        if (saved.stateVersion !== this.game.stateVersion) {
            error(`GameHost: the saved game has stateVersion ${saved.stateVersion}, the game ${this.game.stateVersion}`, 2);
        }
        const state = clonePlain(saved.state, "state"); // both first, as either may throw
        const actions = clonePlain(saved.actions, "log");
        this.currentSeed = saved.seed;
        this.currentState = state;
        this.tickCount = saved.ticks;
        this.lastSequence = saved.sequence;
        this.actionLog.splice(0);
        for (const entry of actions) {
            this.actionLog.push(entry);
        }
        this.snapshot = this.takeSnapshot();
        this.recorder?.began(this.toReplay(), this.snapshot);
    }

    /**
     * Tells a listener of every action and tick from now on, before dispatch or tick returns. A
     * listener cannot change what happens: it may not run the game, and one that throws is reported
     * and removed.
     *
     * @param listener - What to call.
     * @returns Stops the listening.
     *
     * @example
     * ```ts
     * const stop = host.listen({ accepted: (entry) => log(entry.action.type) });
     * ```
     */
    listen(listener: GameHostListener<Action, Event>): (this: void) => void {
        this.listeners.push(listener);
        return () => {
            this.stopListening(listener);
        };
    }

    /**
     * Has a recorder follow the recording from now on, in place of any other.
     *
     * @param recorder - What to call.
     */
    record(recorder: GameHostRecorder<State, Action>): void {
        this.recorder = recorder;
        recorder.began(this.toReplay(), this.snapshot);
    }

    /**
     * Goes back to the last snapshot, forgetting the actions and ticks since: the state before the
     * last action, or in real time the state up to snapshotInterval ticks ago. Events already handed
     * out stay counted.
     */
    rollBack(): void {
        this.refuseListeners("rollBack");
        const { state, ticks, logLength } = this.snapshot;
        this.currentState = clonePlain(state, "state");
        this.tickCount = ticks;
        this.actionLog.splice(logLength);
        this.recorder?.began(this.toReplay(), this.snapshot);
    }

    /**
     * Makes a snapshot the one a rollback goes back to.
     *
     * @param snapshot - The snapshot.
     */
    private replaceSnapshot(snapshot: GameSnapshot<State>): void {
        this.snapshot = snapshot;
        this.recorder?.snapshotTaken(snapshot);
    }

    /**
     * Applies an action or a tick with rollback, and stamps its events.
     *
     * @param action - The action, or the tick action.
     * @param given - A copy of it for a failure to carry, as apply may change the action.
     */
    private step(action: Action | GameTickAction, given: Action | GameTickAction): GameStepResult<Action, Event> {
        const before = this.realTime ? undefined : this.takeSnapshot();
        let returned: Event[] = [];
        const [message, traceback] = cogs_native.guard(() => {
            returned = applyAction(this.game, this.currentState, action);
        });
        if (message !== undefined) {
            this.currentState = (before ?? rebuildFrom(this.game, this.snapshot, this.actionLog, this.tickCount)).state;
            const text = message.startsWith(ERROR_PREFIX) ? message.substring(ERROR_PREFIX.length) : message;
            const failure: GameFailure<Action> = {
                error: text,
                traceback: traceback ?? "",
                action: given,
                seed: this.seed,
                logLength: this.actionLog.length,
            };
            if (this.realTime) {
                failure.tick = this.tickCount;
            }
            this.notify((listener) => {
                listener.rejected?.(clonePlain(failure, "failure"));
            });
            return { ok: false, failure };
        }
        if (before !== undefined) {
            this.replaceSnapshot(before);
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
     * Calls every listener protected, dropping one that throws.
     *
     * @param call - Calls one listener.
     */
    private notify(call: (this: void, listener: GameHostListener<Action, Event>) => void): void {
        this.notifying = true;
        for (const listener of [...this.listeners]) {
            if (!guarded("game listener", call, listener)) {
                this.stopListening(listener);
            }
        }
        this.notifying = false;
    }

    /**
     * Removes a listener, if it is still there.
     *
     * @param listener - The listener.
     */
    private stopListening(listener: GameHostListener<Action, Event>): void {
        const index = this.listeners.indexOf(listener);
        if (index >= 0) {
            this.listeners.splice(index, 1);
        }
    }

    /**
     * Raises an error when a listener is being called, as it may not change the game.
     *
     * @param method - The method called.
     */
    private refuseListeners(method: string): void {
        if (this.notifying) {
            error(`GameHost.${method}: a listener cannot change the game`, 3);
        }
    }
}

/**
 * Copies events for a listener, each by itself, as two may share a table.
 *
 * @param events - The events.
 */
function copyEvents<Event>(events: GameStampedEvent<Event>[]): GameStampedEvent<Event>[] {
    return events.map((event) => clonePlain(event, "event"));
}

export { GameHost };
export type { GameFailure, GameHostListener, GameHostOptions, GameHostRecorder, GameHostSaved, GameLoggedAction, GameReplay, GameStampedEvent, GameStepResult };
