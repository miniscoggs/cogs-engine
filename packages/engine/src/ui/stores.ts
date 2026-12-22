// Stores: state kept outside the components, which they read through selectors. The app says when
// one may have changed, and only the components whose part did render again.

import { useStore } from "./hooks";

/** Where a hook reads state from; changes are announced through checkStore in root.ts. */
interface UiStore<State = unknown> {
    read: (this: void) => State;
}

let gameStore: UiStore | undefined;
let appStore: UiStore | undefined;

/**
 * Sets what useGameState and useAppState read; startGame calls this.
 *
 * @param game - The rules' state.
 * @param app - The app store's state, if the game has one.
 */
function connectStores(game: UiStore, app: UiStore | undefined): void {
    gameStore = game;
    appStore = app;
}

/**
 * Reads part of the game's state, and renders the component again when that part changes after a
 * dispatch or a frame's ticks. A table is compared entry by entry, one level deep, so select the
 * values the component shows and not a table holding others that change.
 *
 * @param selector - Returns the part, from the state of the game startGame runs.
 * @returns The part; a table is a copy, and the same one until an entry changes.
 *
 * @example
 * ```tsx
 * import { h, useGameState } from "@cogs/engine/ui";
 *
 * function Score() {
 *     const score = useGameState((state: CatcherState) => state.score);
 *     return <text font={font}>{score}</text>;
 * }
 * ```
 */
function useGameState<State, Selected>(selector: (this: void, state: State) => Selected): Selected {
    if (gameStore === undefined) {
        throw new Error("ui: useGameState needs a game, which startGame runs");
    }
    return useStore("useGameState", gameStore as UiStore<State>, selector);
}

/**
 * Reads part of the app's state, as {@link useGameState} does the game's.
 *
 * @param selector - Returns the part, from the state of the app given to startGame.
 * @returns The part; a table is a copy, and the same one until an entry changes.
 *
 * @example
 * ```tsx
 * import { useAppState } from "@cogs/engine/ui";
 *
 * const menuOpen = useAppState((state: Screens) => state.menuOpen);
 * ```
 */
function useAppState<State, Selected>(selector: (this: void, state: State) => Selected): Selected {
    if (appStore === undefined) {
        throw new Error("ui: useAppState needs startGame to be given an app, from defineApp");
    }
    return useStore("useAppState", appStore as UiStore<State>, selector);
}

export { connectStores, useAppState, useGameState };
export type { UiStore };
