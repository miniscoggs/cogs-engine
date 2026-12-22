// The app store: state that is not the game's, eg which screen shows and whether a menu is open.
// It works like the rules, with actions applied in place, but nothing in it is replayed.

import { guarded } from "../errors/guarded";
import { checkPlain, clonePlain } from "../game";

/** What {@link defineApp} is given. */
interface AppDefinition<State, Action extends { type: string }> {
    /** Returns the state the app starts in: a plain-data record. */
    initial: (this: void) => State;
    /** Changes the state in place for an action. */
    apply: (this: void, state: State, action: Action) => void;
}

/** What startGame needs of an app store, whatever its types. */
interface AppStoreLink {
    readonly state: unknown;
    /** Sets what to call after each change. */
    connect(changed: (this: void) => void): void;
    /** Returns a copy of the state for a hot reload to carry over. */
    save(): unknown;
    /** Puts back a saved state, keeping the initial value of any field it lacks. */
    restore(saved: unknown): void;
}

/** One game's app state, as {@link defineApp} makes it. */
class AppStore<State extends object, Action extends { type: string }> implements AppStoreLink {
    private readonly definition: AppDefinition<State, Action>;
    private current: State;
    private changed: ((this: void) => void) | undefined;

    /**
     * Makes the store in its initial state.
     *
     * @param definition - The app.
     */
    constructor(definition: AppDefinition<State, Action>) {
        this.definition = definition;
        this.current = definition.initial();
    }

    /** The state; read it, never change it. */
    get state(): State {
        return this.current;
    }

    /**
     * Applies an action, then has the scenes and the components reading the state follow it. When
     * apply throws, or leaves something that is not plain data, the state is put back and the
     * failure logged.
     *
     * @param action - The action.
     * @returns Whether it was applied.
     */
    dispatch(action: Action): boolean {
        const before = clonePlain(this.current, "app state");
        const applied = guarded(`app ${action.type}`, () => {
            this.definition.apply(this.current, action);
            checkPlain(this.current, "app state");
        });
        if (!applied) {
            this.current = before;
            return false;
        }
        this.changed?.();
        return true;
    }

    connect(changed: (this: void) => void): void {
        this.changed = changed;
    }

    save(): unknown {
        return clonePlain(this.current, "app state");
    }

    restore(saved: unknown): void {
        this.current = { ...this.definition.initial(), ...(saved as Partial<State>) };
    }
}

/**
 * Makes the store for what belongs to the app and not to the game's rules. Give it to startGame as
 * `app`: the scene controller is then asked again after every change, components read it with
 * `useAppState`, and a hot reload keeps it.
 *
 * @param definition - The first state and how actions change it.
 * @returns The store.
 *
 * @example
 * ```ts
 * import { defineApp } from "@cogs/engine";
 *
 * interface Screens {
 *     menuOpen: boolean;
 * }
 *
 * export const app = defineApp({
 *     initial: (): Screens => ({ menuOpen: false }),
 *     apply: (state: Screens, action: { type: "setMenu"; open: boolean }) => {
 *         state.menuOpen = action.open;
 *     },
 * });
 * app.dispatch({ type: "setMenu", open: true });
 * ```
 */
function defineApp<State extends object, Action extends { type: string }>(definition: AppDefinition<State, Action>): AppStore<State, Action> {
    return new AppStore(definition);
}

export { AppStore, defineApp };
export type { AppDefinition, AppStoreLink };
