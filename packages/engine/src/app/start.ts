// startGame: configures the app, hosts the game's rules and runs the frame function the engine
// calls once a frame. Every hook a game gives is called protected, so a throwing hook is logged
// with its TypeScript traceback and skipped, and the app recovers (AppGame.recover) and runs on.

import type { Controls } from "../controls";
import { guarded, reportError } from "../errors/guarded";
import { GameHost, parsePlain, serialisePlain } from "../game";
import type { GameFailure, GameHostSaved, GameStampedEvent } from "../game";
import { playReplay } from "../game/replay";
import type { Game, GameAction } from "../rules";
import { SceneDirector } from "../scenes/director";
import type { Scene } from "../scenes/scene";
import { identifyGame } from "../storage/persisted";
import { checkFocusVisibility } from "../ui/behaviours";
import { isUiEvent, routeUiEvent } from "../ui/events";
import type { UiFocusPath } from "../ui/focus";
import { checkStore, failedRoots, flushUi } from "../ui/root";
import { connectStores } from "../ui/stores";
import type { UiStore } from "../ui/stores";
import type { ViewMetrics } from "../view";
import { finishTweens } from "../view/tween";
import { feedBlackBox } from "./black_box";
import { appHooks, inputOpen } from "./hooks";
import type { AppHooksGame } from "./hooks";
import { checkInputLabels, endCapture, installControls } from "./input";
import { failureError, saveReport } from "./report";
import type { SettingsLink } from "./settings";
import type { AppStoreLink } from "./store";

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
    /** The window's size, the display's or UI's scale, or the safe area changed: all of them, as they are now. */
    | ({ type: "resize" } & ViewMetrics)
    | { type: "backgrounded" | "foregrounded" }
    /** The player picked up another device, so hints change. */
    | { type: "inputDevice"; device: cogs_native.InputDevice }
    /** gamepadDisconnected is for the controller in use only. */
    | { type: "gamepadConnected" | "gamepadDisconnected" };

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
interface AppConfig<State, Action extends GameAction, Event, Observation, Player, Context extends string = string> {
    /**
     * Names the folder the player's files are kept in: lower-case letters, digits, - and _. Changing
     * it later loses sight of what players have saved.
     */
    id: string;
    /** The game's version, eg "1.2.0", noted in the player's files; "0.0.0" by default. */
    version?: string;
    /** The window's title. */
    title: string;
    /** The area of the world the camera shows, fitted to the window and centred. */
    designSize: { width: number; height: number };
    /**
     * The game's actions and what drives them, from defineControls; added to the engine's defaults
     * (confirm, cancel, pointer_press, pointer_drag and quit), which always work. The scenes say
     * which contexts are active; in a game without scenes all of them are.
     */
    controls?: Controls<string, Context>;
    game: Game<State, Action, Event, Observation, Player>;
    /** The app's own state, from defineApp: what is not the game's, eg the current screen. */
    app?: AppStoreLink;
    /**
     * The player's settings, from defineSettings. They are loaded and in force before start is
     * called, with the controls the player chose.
     */
    settings?: SettingsLink;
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
    scenes?: readonly Scene<State, Action, Event, NoInfer<Context> | "ui">[];
    /**
     * The scene ids wanted now, from the bottom of the stack up, worked out from the app's state.
     * Called after start, every dispatch, to the game or the app, and every frame; the stack follows by the smallest change.
     */
    controller?: (this: void, app: AppGame<State, Action, Event, Observation, Player>) => readonly string[];
    /**
     * Puts the app store back on the game's menu. Called when errors keep coming although the scenes
     * were rebuilt and the game rolled back, once the settings are saved and every scene has exited.
     */
    recover?: (this: void, app: AppGame<State, Action, Event, Observation, Player>) => void;
}

/** The rungs of the engine's error ladder that the script carries out, as error_ladder.h numbers them. */
const RUNG = { skipHandler: 1, rebuildScene: 2, rollBack: 3, returnToMenu: 4 };

/** What a hot reload carries from the old script to the new one, as plain-data text. */
interface AppCarried<State, Action> {
    host: GameHostSaved<State, Action>;
    viewMemories: Record<string, unknown>;
    /** Where the focus last was, by scene id. */
    focusPaths: Record<string, UiFocusPath>;
    /** The app store's state, if the game has one. */
    app?: unknown;
}

/** A running game, as startGame returns it and hands to every hook. */
class AppGame<State, Action extends GameAction, Event, Observation, Player> {
    readonly host: GameHost<State, Action, Event, Observation, Player>;
    /** The scene director, when the config gave scenes and a controller. */
    readonly scenes: SceneDirector<State, Action, Event> | undefined;
    /**
     * The storage name of the report the engine made of the last run, when that crashed: a game may tell
     * its player. Absent in every run after the one that follows the crash.
     */
    readonly crashReport: string | undefined = cogs_native.app_crash_report();
    private readonly config: AppConfig<State, Action, Event, Observation, Player>;
    private readonly gameStore: UiStore = { read: () => this.host.state };
    private readonly appStore: UiStore | undefined;
    private latestFailure: GameFailure<Action> | undefined;

    /**
     * Runs the game's rules for startGame.
     *
     * @param config - The app's configuration.
     * @param host - The host running the rules, new or carried over a hot reload.
     * @param carried - What a hot reload carried over, if there was one.
     */
    constructor(
        config: AppConfig<State, Action, Event, Observation, Player>,
        host: GameHost<State, Action, Event, Observation, Player>,
        carried?: AppCarried<State, Action>,
    ) {
        this.config = config;
        this.host = host;
        const appState = config.app;
        if (appState !== undefined) {
            const appStore: UiStore = { read: () => appState.state };
            this.appStore = appStore;
            appState.connect(() => this.follow(appStore));
        }
        const settings = config.settings;
        settings?.connect(() => this.follow(settings.store));
        connectStores(this.gameStore, this.appStore);
        const controller = config.controller;
        this.scenes =
            config.scenes === undefined || controller === undefined
                ? undefined
                : new SceneDirector({
                      scenes: config.scenes,
                      controller: () => controller(this),
                      state: () => this.host.state,
                      dispatch: (action) => this.dispatch(action),
                      viewMemories: carried?.viewMemories,
                      focusPaths: carried?.focusPaths,
                      instantFirstChange: carried !== undefined,
                  });
    }

    /** The rules' state; read it, never change it. */
    get state(): State {
        return this.host.state;
    }

    /** The app store's state, if the game has one; read it, never change it. */
    get appState(): unknown {
        return this.config.app?.state;
    }

    /** The last action or tick the rules threw on, whole, if any has. */
    get lastFailure(): GameFailure<Action> | undefined {
        return this.latestFailure;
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
            this.fail(result.failure);
            return false;
        }
        this.deliver(result.events);
        this.follow(this.gameStore);
        return true;
    }

    /**
     * Runs one tick of a real-time game and hands out its events; the frame does this by itself. One
     * the rules throw on changes nothing and is logged.
     *
     * @returns Whether it ran.
     */
    tick(): boolean {
        const result = this.host.tick();
        if (!result.ok) {
            this.fail(result.failure);
            return false;
        }
        this.deliver(result.events);
        return true;
    }

    /**
     * Returns the game, the app's state and what the scenes remember as text, for a hot reload to carry
     * over; what goes to a file instead, eg the settings, is saved there for the new script to load.
     */
    save(): string {
        this.flush();
        const carried: AppCarried<State, Action> = {
            host: this.host.save(),
            viewMemories: this.scenes?.viewMemories() ?? {},
            focusPaths: this.scenes?.focusPaths() ?? {},
            app: this.config.app?.save(),
        };
        return serialisePlain(carried, "carried");
    }

    /** Saves now what is waiting to be: the engine calls this before the app closes or goes to the background. */
    flush(): void {
        this.config.settings?.flush();
    }

    /**
     * Recovers from an error the frame had, as far as a rung says; the engine calls it. Whatever threw
     * was already skipped. UI that a throw took down is mounted again on every rung, or it would stay
     * gone; one that throws again is an error of the next frame, which goes a rung further.
     *
     * @param rung - 1 to 4.
     */
    recover(rung: number): void {
        const roots = failedRoots(); // now, so that one that fails below waits for the next rung
        if (rung === RUNG.skipHandler) {
            this.scenes?.retryFailed();
        } else if (rung === RUNG.rebuildScene) {
            this.scenes?.rebuild("top");
        } else if (rung === RUNG.rollBack) {
            this.host.rollBack();
            this.rebuildViews();
        } else if (rung === RUNG.returnToMenu) {
            this.returnToMenu();
        }
        roots.forEach((root) => {
            root.retry();
        });
        flushUi();
    }

    /**
     * Builds every scene's view again from the game's state and brings the UI in step with it, for when
     * the state was replaced and not reached by play, eg by GameHost.restore. View memories stay.
     */
    rebuildViews(): void {
        this.scenes?.rebuild("all");
        checkStore(this.gameStore);
        flushUi();
    }

    /** Quits the app with success after this frame. */
    quit(): void {
        cogs_native.app_quit();
    }

    /**
     * Runs one frame: input, finished tweens, ticks, the frame hook, the scenes, then the UI whose state
     * changed.
     *
     * @param batch - The engine's frame batch.
     */
    runFrame(batch: cogs_native.FrameBatch): void {
        this.config.settings?.update(batch.delta);
        const inputHook = this.config.input;
        for (let index = 0; index < batch.eventCount; index++) {
            const event = batch.events[index];
            if (event?.type === "inputCaptured") {
                guarded("input capture", endCapture, event.binding);
            }
            if (event !== undefined && isPlayerInput(event) && !inputOpen()) {
                continue;
            }
            if (event !== undefined && isUiEvent(event)) {
                if (this.scenes === undefined) {
                    routeUiEvent(event);
                } else {
                    this.scenes.uiEvent(event);
                }
                continue;
            }
            if (event === undefined || !isAppInput(event)) {
                continue;
            }
            if (inputHook !== undefined) {
                guarded("input", inputHook, this, event);
            }
            this.scenes?.input(event);
        }
        finishTweens(batch);
        const drive = appHooks.drive;
        if (drive !== undefined) {
            guarded("app hook", drive, this as unknown as AppHooksGame, batch);
        } else if (this.host.realTime) {
            for (let tick = 0; tick < batch.ticks; tick++) {
                this.tick();
            }
        }
        if (this.host.realTime && batch.ticks > 0) {
            checkStore(this.gameStore);
        }
        const frame: AppFrame = { ticks: batch.ticks, alpha: batch.alpha, delta: batch.delta };
        const frameHook = this.config.frame;
        if (frameHook !== undefined) {
            guarded("frame", frameHook, this, frame);
        }
        this.scenes?.frame(frame);
        checkFocusVisibility();
        checkInputLabels();
        flushUi();
        this.scenes?.followFocus();
    }

    /**
     * Keeps and reports an action or tick the rules threw on, which the host has undone.
     *
     * @param failure - What failed.
     */
    private fail(failure: GameFailure<Action>): void {
        this.latestFailure = failure;
        logFailure(failure);
        reportError(failureError(failure));
    }

    /** Starts the scenes afresh from wherever the recover hook puts the app. */
    private returnToMenu(): void {
        this.flush();
        this.scenes?.reset();
        const hook = this.config.recover;
        if (hook !== undefined) {
            guarded("recover", hook, this);
        }
        this.scenes?.reconcile();
    }

    /**
     * Brings the scenes and the UI in step with a store that changed.
     *
     * @param store - The store.
     */
    private follow(store: UiStore): void {
        this.scenes?.reconcile(); // first, as it may unmount what reads the store
        checkStore(store);
        flushUi();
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
                guarded("game event", hook, this, event);
            }
            this.scenes?.gameEvent(event.event);
        }
    }
}

/**
 * Returns whether an event is for the game's input hooks; a captured binding is for whoever asked for
 * it.
 *
 * @param event - The event, from the frame batch.
 */
function isAppInput(event: cogs_native.FrameEvent): event is cogs_native.FrameEvent & AppInputEvent {
    return event.type !== "inputCaptured" && !isUiEvent(event);
}

/**
 * Returns whether an event is something the player did, not the window or where the focus went.
 *
 * @param event - The event, from the frame batch.
 */
function isPlayerInput(event: cogs_native.FrameEvent): boolean {
    if (isUiEvent(event)) {
        return event.type !== "uiFocus" && event.type !== "uiBlur";
    }
    return event.type.startsWith("action") || event.type.startsWith("pointer");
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
 * Reads what a hot reload, or an earlier run, carried over, if this load is given any; logs and returns nothing when the
 * text does not parse.
 */
function readCarried<State, Action>(): AppCarried<State, Action> | undefined {
    const text = cogs_native.app_carried_state();
    if (text === undefined) {
        return undefined;
    }
    const [parsed, value] = pcall(parsePlain, text);
    if (!parsed || typeof value !== "object" || value === null || !("host" in value)) {
        cogs_native.log(`hot reload: the carried state is unreadable (${tostring(value)}); the game restarts`);
        return undefined;
    }
    return value as AppCarried<State, Action>;
}

/**
 * Returns the host a hot reload carries on with: the saved one when the stateVersion is unchanged,
 * else a fresh start or a replay of the action log into the new rules, as the game chose. A replay
 * stops at the first action or tick the new rules reject.
 *
 * @param game - The game, as the new script defines it.
 * @param saved - The old script's host.
 * @param seed - The seed a fresh start uses.
 */
function carriedHost<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    saved: GameHostSaved<State, Action>,
    seed: number,
): GameHost<State, Action, Event, Observation, Player> {
    if (saved.stateVersion === game.stateVersion) {
        return GameHost.resume(game, saved);
    }
    const change = `stateVersion ${tostring(saved.stateVersion)} -> ${tostring(game.stateVersion)}`;
    if (game.onStateVersionChange === "restart") {
        cogs_native.log(`hot reload: ${change}; the game restarts`);
        return new GameHost(game, seed);
    }
    const realTime = game.tickRate !== undefined;
    const { host, result } = playReplay(
        game,
        {
            seed: saved.seed,
            stateVersion: game.stateVersion,
            ticks: realTime ? saved.ticks : undefined,
            actions: saved.actions.map((entry) => ({ ...entry, tick: realTime ? entry.tick : undefined })),
        },
        { stopAtRejection: true },
    );
    const rejection = result.rejections[result.rejections.length - 1];
    if (result.stopped && rejection !== undefined) {
        cogs_native.log(`hot reload: ${change}; the replay stopped where the new rules rejected it`);
        logFailure(rejection);
    } else {
        cogs_native.log(`hot reload: ${change}; replayed ${tostring(saved.actions.length)} actions`);
    }
    return host;
}

/**
 * Starts a game: sets the window title, design size and controls, hosts the rules and has the
 * engine call it once a frame. Call it once, from the bundle's entry file. After a hot reload it
 * carries on from what the previous script saved, as the game's onStateVersionChange says when
 * its stateVersion changed.
 *
 * @param config - The app's settings, the game and its hooks.
 * @returns The running game.
 *
 * @example
 * ```ts
 * import { createSprite, defineControls, startGame } from "@cogs/engine";
 *
 * import { catcher } from "./rules/catcher";
 *
 * startGame({
 *     id: "cog-catcher",
 *     title: "Cog Catcher",
 *     designSize: { width: 1280, height: 720 },
 *     controls: defineControls({
 *         contexts: { play: ["left", "right"] },
 *         presets: { keyboard: [{ id: "standard", bindings: { left: ["Left", "A"], right: ["Right", "D"] } }] },
 *     }),
 *     game: catcher,
 *     start: () => createSprite("screen", { size: { x: 64, y: 64 } }),
 * });
 * ```
 */
function startGame<State, Action extends GameAction, Event, Observation, Player, Context extends string = never>(
    config: AppConfig<State, Action, Event, Observation, Player, Context>,
): AppGame<State, Action, Event, Observation, Player> {
    const version = config.version ?? "0.0.0";
    cogs_native.app_configure(
        config.id,
        config.title,
        config.designSize.width,
        config.designSize.height,
        config.game.tickRate ?? 0,
        version,
        config.game.stateVersion,
    );
    identifyGame(config.id, version);
    if (config.controls !== undefined) {
        installControls(config.controls);
    }
    config.settings?.load(config.controls);
    Object.assign(config.game.extensions, appHooks.extensions);
    const seed = appHooks.seed?.() ?? config.seed ?? math.random(1, 2147483646);
    const carried = readCarried<State, Action>();
    const host = carried === undefined ? new GameHost(config.game, seed) : carriedHost(config.game, carried.host, seed);
    feedBlackBox(host);
    const appState = carried === undefined ? appHooks.appState?.() : carried.app;
    if (appState !== undefined) {
        config.app?.restore(appState);
    }
    const app = new AppGame(config, host, carried);
    const anyApp = app as unknown as AppHooksGame;
    for (const started of appHooks.started) {
        guarded("app hook", started, anyApp);
    }
    if (app.scenes === undefined) {
        cogs_native.input_set_contexts((config.controls?.contexts ?? []).map((context) => context.id));
    }
    cogs_native.app_start(
        (batch) => {
            app.runFrame(batch);
        },
        () => app.save(),
        () => {
            app.flush();
        },
        (rung) => {
            app.recover(rung);
        },
        (reason, what, message = "", traceback = "") =>
            saveReport(anyApp, reason, what === undefined ? undefined : { what, message, traceback }),
    );
    const start = config.start;
    if (start !== undefined) {
        guarded("start", start, app);
    }
    app.scenes?.reconcile();
    return app;
}

export { AppGame, startGame };
export type { AppConfig, AppFrame, AppInputEvent };
