// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./tools/native.d.ts" />

// Actions that only debug code dispatches, eg to spawn something. The host logs them like the game's
// own, so a report holds them and replays with a bundle that imports the files that define them.

import { appHooks } from "../app/hooks";
import type { AppHooksGame } from "../app/hooks";
import type { Game, GameAction, GameExtension } from "../rules";
import requireLibrary from "./require_library";

const PREFIX = "debug";

/** An action from {@link defineDebugAction}, for {@link dispatchDebug}. */
interface DebugAction<Payload extends object> {
    /** The type its actions are logged with, eg "debug.spawn". */
    readonly type: string;
    /** Changes the state, as a game's own apply does. */
    readonly apply: (this: void, state: never, payload: Payload) => unknown[];
}

const definedActions = new Map<string, DebugAction<never>>();
let running: AppHooksGame | undefined;

/**
 * Applies a debug action by its type.
 *
 * @param state - The game's state, changed in place.
 * @param action - The action, as dispatched or as a replay holds it.
 */
const applyDebugAction: GameExtension<unknown, unknown> = (state, action) => {
    const defined = definedActions.get(action.type);
    if (defined === undefined) {
        throw new Error(`unknown action ${action.type}: the bundle's entry must import the file that defines it`);
    }
    return defined.apply(state as never, action as never); // dispatchDebug checked the payload's type
};

appHooks.extensions[PREFIX] = applyDebugAction;
appHooks.started.push((app) => {
    running = app;
});

/**
 * Defines an action that debug code can dispatch to the running game. Call it while the bundle loads,
 * from a file that both the game's debug entry and its headless debug entry import.
 *
 * @param name - What follows "debug." in the action's type.
 * @param apply - Changes the state in place, keeping it plain data, and returns the game's events it
 *     caused. As with a game's own apply, a throw is rolled back, and it must depend on nothing but the
 *     state and the payload, or a replay ends differently.
 *
 * @example
 * ```ts
 * import { defineDebugAction, dispatchDebug } from "@cogs/engine/debug/actions";
 *
 * const spawn = defineDebugAction("spawn", (state: CatcherState, { lane }: { lane: number }) => {
 *     state.cogs.push({ id: state.nextId++, lane, y: 0 });
 *     return [];
 * });
 *
 * dispatchDebug(spawn, { lane: 2 });
 * ```
 */
function defineDebugAction<State, Payload extends object>(
    name: string,
    apply: (this: void, state: State, payload: Payload) => unknown[],
): DebugAction<Payload> {
    const actionType = `${PREFIX}.${name}`;
    if (definedActions.has(actionType)) {
        throw new Error(`cannot define the debug action '${name}': there is already one of that name`);
    }
    const action: DebugAction<Payload> = { type: actionType, apply };
    definedActions.set(actionType, action);
    return action;
}

/**
 * Dispatches a debug action to the running game, from a command or a display. Throws in an app built
 * without the write tools, or before the game has started.
 *
 * @param action - From {@link defineDebugAction}.
 * @param payload - What it is given, as plain data.
 * @returns Whether it was accepted; one that throws is a rules error like any other.
 */
function dispatchDebug<Payload extends object>(action: DebugAction<Payload>, payload: NoInfer<Payload>): boolean {
    requireLibrary("actions", "tools", "tools_linked");
    if (running === undefined) {
        throw new Error(`cannot dispatch ${action.type}: no game has started`);
    }
    return running.dispatch({ ...payload, type: action.type });
}

/**
 * Lets a game that startGame does not run, eg one a headless bundle replays, apply the debug actions
 * that are defined.
 *
 * @param game - The game.
 *
 * @example
 * ```ts
 * import { replayFile } from "@cogs/engine";
 * import { installDebugActions } from "@cogs/engine/debug/actions";
 * import "@cogs/engine/debug/tools/set_value";
 *
 * installDebugActions(countGame);
 * const passed = replayFile(countGame, text);
 * ```
 */
function installDebugActions<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
): void {
    game.extensions[PREFIX] = applyDebugAction as GameExtension<State, Event>; // the events are the game's own
}

export { defineDebugAction, dispatchDebug, installDebugActions };
export type { DebugAction };
