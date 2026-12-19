// startGame: configures the app, hosts the game's rules and runs the frame function the engine
// calls once a frame. Every hook a game gives is called protected, so a throwing hook is logged
// with its TypeScript traceback and skipped, and the app runs on.

import { GameHost } from "../game";
import type { GameFailure, GameStampedEvent } from "../game";
import type { Game, GameAction } from "../rules";
import { SceneDirector } from "../scenes/director";
import type { Scene } from "../scenes/scene";
import { finishTweens } from "../view/tween";

/** An input or window event, valid only during the call it is passed to. */
type AppInputEvent =
    | { type: "actionPressed" | "actionReleased"; action: string }
    | {
          type: "pointerDown" | "pointerMove" | "pointerUp";
          /** 0 for the mouse, touches from 1. */
          id: number;
          touch: boolean;
          /** Screen-root coordinates. */
          x: number;
          y: number;
          /** World coordinates. */
          worldX: number;
          worldY: number;
      }
    | { type: "resize"; width: number; height: number }
    | { type: "backgrounded" | "foregrounded" };

/** What a frame brought, after its ticks ran. */
interface AppFrame {
    /** Ticks run this frame; always 0 for a turn-based game. */
    ticks: number;
    /** How far real time is between the last tick and the next, for drawing between them. */
    alpha: number;
    /** Unscaled real seconds since the last frame. */
    delta: number;
}

/** What startGame needs: the app's settings, the game's rules and the hooks that draw it. */
interface AppConfig<State, Action extends GameAction, Event, Observation, Player> {
    /** The window's title. */
    title: string;
    /** The area the view is laid out in, fitted to the window and centred. */
    designSize: { width: number; height: number };
    /**
     * Actions and what drives them: SDL key names (eg "Space", "A", "Left"), "mouse:left",
     * "mouse:middle", "mouse:right", "touch" or "drag". Added to the engine's defaults (confirm,
     * cancel, pointer_press, pointer_drag and quit).
     */
    actions?: Readonly<Record<string, readonly string[]>>;
    game: Game<State, Action, Event, Observation, Player>;
    /** The rules' seed; a random one by default. */
    seed?: number;
    /** Called once, while the bundle loads, eg to load assets and build the view. */
    start?: (this: void, app: AppGame<State, Action, Event, Observation, Player>) => void;
    /** Called for each input and window event, in arrival order, before the frame's ticks. */
    input?: (this: void, app: AppGame<State, Action, Event, Observation, Player>, event: AppInputEvent) => void;
    /** Called for each event the rules return, from an action or a tick. */
    gameEvent?: (this: void, app: AppGame<State, Action, Event, Observation, Player>, event: GameStampedEvent<Event>) => void;
    /** Called once a frame, after the ticks. */
    frame?: (this: void, app: AppGame<State, Action, Event, Observation, Player>, frame: AppFrame) => void;
    /** The game's scenes, which the controller names by id. */
    scenes?: readonly Scene<State, Action, Event>[];
    /**
     * The scene ids wanted now, from the bottom of the stack up, worked out from the app's state.
     * Called after start, every dispatch and every frame; the stack follows by the smallest change.
     */
    controller?: (this: void, app: AppGame<State, Action, Event, Observation, Player>) => readonly string[];
}

/** A running game, as startGame returns it and hands to every hook. */
class AppGame<State, Action extends GameAction, Event, Observation, Player> {
    readonly host: GameHost<State, Action, Event, Observation, Player>;
    /** The scene director, when the config gave scenes and a controller. */
    readonly scenes: SceneDirector<State, Action, Event> | undefined;
    private readonly config: AppConfig<State, Action, Event, Observation, Player>;

    /**
     * Hosts the game's rules for startGame.
     *
     * @param config - The app's configuration.
     * @param seed - The rules' seed.
     */
    constructor(config: AppConfig<State, Action, Event, Observation, Player>, seed: number) {
        this.config = config;
        this.host = new GameHost(config.game, seed);
        const controller = config.controller;
        this.scenes =
            config.scenes === undefined || controller === undefined
                ? undefined
                : new SceneDirector({
                      scenes: config.scenes,
                      controller: () => controller(this),
                      state: () => this.host.state,
                      dispatch: (action) => this.dispatch(action),
                      designSize: config.designSize,
                  });
    }

    /** The rules' state; read it, never change it. */
    get state(): State {
        return this.host.state;
    }

    /**
     * Applies a player action to the rules and hands its events to the gameEvent hook. An action
     * the rules reject changes nothing and is logged.
     *
     * @param action - The action.
     * @returns Whether the rules accepted it.
     */
    dispatch(action: Action): boolean {
        const result = this.host.dispatch(action, cogs_native.clock_play_time());
        if (!result.ok) {
            logFailure(result.failure);
            return false;
        }
        this.deliver(result.events);
        this.scenes?.reconcile();
        return true;
    }

    /** Quits the app with success after this frame. */
    quit(): void {
        cogs_native.app_quit();
    }

    /**
     * Runs one frame: input, finished tweens, ticks, the frame hook, then the scenes.
     *
     * @param batch - The engine's frame batch.
     */
    runFrame(batch: cogs_native.FrameBatch): void {
        const inputHook = this.config.input;
        for (let index = 0; index < batch.eventCount; index++) {
            const event = batch.events[index];
            if (event === undefined) {
                continue;
            }
            if (inputHook !== undefined) {
                cogs_native.guard("input", inputHook, this, event as AppInputEvent);
            }
            this.scenes?.input(event);
        }
        finishTweens(batch);
        if (this.host.realTime) {
            for (let tick = 0; tick < batch.ticks; tick++) {
                const result = this.host.tick();
                if (result.ok) {
                    this.deliver(result.events);
                } else {
                    logFailure(result.failure);
                }
            }
        }
        const frame: AppFrame = { ticks: batch.ticks, alpha: batch.alpha, delta: batch.delta };
        const frameHook = this.config.frame;
        if (frameHook !== undefined) {
            cogs_native.guard("frame", frameHook, this, frame);
        }
        this.scenes?.frame(frame);
    }

    /**
     * Hands stamped events to the gameEvent hook and the scenes, each protected.
     *
     * @param events - The events, in order.
     */
    private deliver(events: GameStampedEvent<Event>[]): void {
        const hook = this.config.gameEvent;
        for (const event of events) {
            if (hook !== undefined) {
                cogs_native.guard("game event", hook, this, event);
            }
            this.scenes?.gameEvent(event.event);
        }
    }
}

/**
 * Logs an action or tick the rules rejected.
 *
 * @param failure - What failed.
 */
function logFailure<Action extends GameAction>(failure: GameFailure<Action>): void {
    const tick = failure.tick === undefined ? "" : ` at tick ${tostring(failure.tick)}`;
    cogs_native.log(`game: ${failure.action.type} rejected${tick}: ${failure.error}`);
}

/**
 * Starts a game: sets the window title, design size and actions, hosts the rules and has the
 * engine call it once a frame. Call it once, from the bundle's entry file.
 *
 * @param config - The app's settings, the game and its hooks.
 * @returns The running game.
 *
 * @example
 * ```ts
 * import { createSprite, startGame } from "@cogs/engine";
 *
 * import { catcher } from "./rules/catcher";
 *
 * startGame({
 *     title: "Cog Catcher",
 *     designSize: { width: 1280, height: 720 },
 *     actions: { left: ["Left", "A"], right: ["Right", "D"] },
 *     game: catcher,
 *     start: () => createSprite("screen", { size: { x: 64, y: 64 } }),
 * });
 * ```
 */
function startGame<State, Action extends GameAction, Event, Observation, Player>(
    config: AppConfig<State, Action, Event, Observation, Player>,
): AppGame<State, Action, Event, Observation, Player> {
    cogs_native.app_configure(config.title, config.designSize.width, config.designSize.height, config.game.tickRate ?? 0);
    for (const [action, sources] of Object.entries(config.actions ?? {})) {
        for (const source of sources) {
            cogs_native.input_bind(action, source);
        }
    }
    const seed = config.seed ?? math.random(1, 2147483646);
    const app = new AppGame(config, seed);
    cogs_native.app_start((batch) => {
        app.runFrame(batch);
    });
    const start = config.start;
    if (start !== undefined) {
        cogs_native.guard("start", start, app);
    }
    app.scenes?.reconcile();
    return app;
}

export { AppGame, startGame };
export type { AppConfig, AppFrame, AppInputEvent };
