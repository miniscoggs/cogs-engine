// Hooks: what a function component keeps between renders. Each call takes the next slot of the
// component being rendered, so a component must call the same hooks in the same order every time.

import { guarded } from "../errors/guarded";
import { shallowEqual } from "./equal";
import type { UiInstance } from "./instance";
import type { UiComponent, UiElementProps, UiNode } from "./jsx";
import type { UiStore } from "./stores";

/** A box whose content survives renders; changing it renders nothing. */
interface UiRef<Value> {
    current: Value;
}

/** Sets a state to a value, or to what a function makes of the current one. */
type UiSetState<Value> = (next: Value | ((current: Value) => Value)) => void;

/** What an effect may return, to undo it. */
type UiEffectCleanup = () => void;

/** Values a memo or an effect depends on, compared one by one with ===. */
type UiDependencies = readonly unknown[];

/** A value handed to every component below its Provider, as {@link createContext} makes it. */
interface UiContext<Value> {
    readonly defaultValue: Value;
    readonly Provider: UiComponent<{ value: Value; children?: UiNode }>;
}

interface UiStateHook {
    kind: "useState";
    value: unknown;
    set: UiSetState<unknown>;
}

interface UiReducerHook {
    kind: "useReducer";
    value: unknown;
    reducer: (this: void, state: unknown, action: unknown) => unknown;
    dispatch: (this: void, action: unknown) => void;
}

interface UiEffectHook {
    kind: "useEffect";
    dependencies: UiDependencies | undefined;
    /** Waiting for the commit. */
    pending: ((this: void) => unknown) | undefined;
    cleanup: UiEffectCleanup | undefined;
}

interface UiRefHook {
    kind: "useRef";
    ref: UiRef<unknown>;
}

interface UiMemoHook {
    kind: "useMemo";
    dependencies: UiDependencies;
    value: unknown;
}

interface UiContextHook {
    kind: "useContext";
    context: unknown;
    /** The nearest provider above; undefined reads the default. */
    provider: UiInstance | undefined;
}

/** Any hook that reads a store. */
interface UiStoreHook {
    kind: "useGameState" | "useAppState" | "useFocusable" | "useInputLabel" | "useControlsSelection" | "useSetting";
    instance: UiInstance;
    store: UiStore;
    selector: (this: void, state: unknown) => unknown;
    /** A copy, as the state is changed in place. */
    value: unknown;
}

type UiHook = UiStateHook | UiReducerHook | UiEffectHook | UiRefHook | UiMemoHook | UiContextHook | UiStoreHook;

let rendering: UiInstance | undefined;
let hookIndex = 0;

/** Returns whether a component is being rendered now. */
function isRendering(): boolean {
    return rendering !== undefined;
}

/** Forgets the component being rendered, after it threw. */
function abandonRender(): void {
    rendering = undefined;
}

/**
 * Calls an instance's component with its hooks at hand.
 *
 * @param instance - A component's instance.
 * @returns What the component returned.
 */
function renderWithHooks(instance: UiInstance): UiNode {
    rendering = instance;
    hookIndex = 0;
    const component = instance.element.type as UiComponent<UiElementProps>;
    const result = component(instance.element.props);
    if (hookIndex < instance.hooks.length) {
        throw new Error(`ui: a component called ${hookIndex} hooks after ${instance.hooks.length} before; call the same ones every render`);
    }
    instance.rendered = true;
    rendering = undefined;
    return result;
}

/**
 * Returns the slot of the hook being called, creating it in the component's first render.
 *
 * @param kind - The hook's name.
 * @param create - Makes the slot.
 */
function nextHook<Hook extends UiHook>(kind: Hook["kind"], create: (instance: UiInstance) => Hook): Hook {
    const instance = rendering;
    if (instance === undefined) {
        throw new Error(`ui: ${kind} was called outside a component's render`);
    }
    const hook = instance.hooks[hookIndex];
    hookIndex++;
    if (hook === undefined) {
        if (instance.rendered) {
            throw new Error(`ui: a component called ${kind} as an extra hook; call the same ones every render`);
        }
        const created = create(instance);
        instance.hooks.push(created);
        return created;
    }
    if (hook.kind !== kind) {
        throw new Error(`ui: hook ${hookIndex} of a component was ${hook.kind} and is now ${kind}; call the same ones every render`);
    }
    return hook as Hook;
}

/**
 * Stores a hook's new value and has its component render again if it differs.
 *
 * @param instance - The component.
 * @param hook - The hook.
 * @param value - The new value.
 */
function changeValue(instance: UiInstance, hook: { value: unknown }, value: unknown): void {
    if (hook.value !== value) {
        hook.value = value;
        instance.root.schedule(instance);
    }
}

/**
 * Keeps a value between renders. Setting it renders the component again at the next flush, once
 * however often it is set.
 *
 * @param initial - The first value, or a function that makes it.
 * @returns The value and its setter, which is the same function every render.
 *
 * @example
 * ```tsx
 * import { h, useState } from "@cogs/engine/ui";
 *
 * function Counter() {
 *     const [count, setCount] = useState(0);
 *     useEffect(() => {
 *         wait(1).onFinish(() => setCount((current) => current + 1));
 *     }, [count]);
 *     return <text font={font}>{count}</text>;
 * }
 * ```
 */
function useState<Value>(initial: Value | (() => Value)): [Value, UiSetState<Value>] {
    const hook = nextHook<UiStateHook>("useState", (instance) => {
        const created: UiStateHook = {
            kind: "useState",
            value: typeof initial === "function" ? (initial as () => Value)() : initial,
            set: (next) => {
                const value = typeof next === "function" ? (next as (current: unknown) => unknown)(created.value) : next;
                changeValue(instance, created, value);
            },
        };
        return created;
    });
    return [hook.value as Value, hook.set as UiSetState<Value>];
}

/**
 * Keeps a value changed only by actions a reducer applies.
 *
 * @param reducer - Returns the next state; the latest render's is used.
 * @param initial - The first state.
 * @returns The state and its dispatch, which is the same function every render.
 *
 * @example
 * ```tsx
 * import { useReducer } from "@cogs/engine/ui";
 *
 * const [open, toggle] = useReducer((current: boolean, _action: "toggle") => !current, false);
 * ```
 */
function useReducer<State, Action>(reducer: (state: State, action: Action) => State, initial: State): [State, (action: Action) => void] {
    const hook = nextHook<UiReducerHook>("useReducer", (instance) => {
        const created: UiReducerHook = {
            kind: "useReducer",
            value: initial,
            reducer: reducer as UiReducerHook["reducer"],
            dispatch: (action) => {
                changeValue(instance, created, created.reducer(created.value, action));
            },
        };
        return created;
    });
    hook.reducer = reducer as UiReducerHook["reducer"];
    return [hook.value as State, hook.dispatch];
}

/**
 * Runs a function once the render is on screen: after the first one, and after each in which a
 * dependency changed. Children's effects run before their parents'.
 *
 * @param effect - May return a function that undoes it, called before it next runs and on unmount.
 * @param dependencies - What it depends on; left out, it runs after every render.
 *
 * @example
 * ```tsx
 * import { h, useEffect, useRef } from "@cogs/engine/ui";
 *
 * function Banner() {
 *     const box = useRef<ViewNode>();
 *     useEffect(() => {
 *         box.current?.tween({ opacity: 1 }, { duration: 0.3 });
 *     }, []);
 *     return <box ref={box} opacity={0} />;
 * }
 * ```
 */
function useEffect(effect: () => void | UiEffectCleanup, dependencies?: UiDependencies): void {
    const hook = nextHook<UiEffectHook>("useEffect", () => ({
        kind: "useEffect",
        dependencies: undefined,
        pending: effect,
        cleanup: undefined,
    }));
    if (dependencies === undefined || !shallowEqual(hook.dependencies, dependencies)) {
        hook.pending = effect;
    }
    hook.dependencies = dependencies;
}

/**
 * Keeps a box between renders, eg for a host element's node through its `ref` prop.
 *
 * @param initial - What it holds at first.
 * @returns The same box every render.
 *
 * @example
 * ```tsx
 * import { useRef } from "@cogs/engine/ui";
 *
 * const box = useRef<ViewNode>();
 * ```
 */
function useRef<Value>(initial: Value): UiRef<Value>;
function useRef<Value>(): UiRef<Value | undefined>;
function useRef(initial?: unknown): UiRef<unknown> {
    return nextHook<UiRefHook>("useRef", () => ({ kind: "useRef", ref: { current: initial } })).ref;
}

/**
 * Keeps a computed value until a dependency changes.
 *
 * @param compute - Makes the value.
 * @param dependencies - What it is made from.
 * @returns The value.
 *
 * @example
 * ```tsx
 * import { useMemo } from "@cogs/engine/ui";
 *
 * const total = useMemo(() => scores.reduce((sum, score) => sum + score, 0), [scores]);
 * ```
 */
function useMemo<Value>(compute: () => Value, dependencies: UiDependencies): Value {
    const hook = nextHook<UiMemoHook>("useMemo", () => ({ kind: "useMemo", dependencies, value: compute() }));
    if (!shallowEqual(hook.dependencies, dependencies)) {
        hook.dependencies = dependencies;
        hook.value = compute();
    }
    return hook.value as Value;
}

/**
 * Makes a context: a value any component below its Provider reads with {@link useContext}.
 *
 * @param defaultValue - What a component with no Provider above it reads.
 *
 * @example
 * ```tsx
 * import { createContext, h } from "@cogs/engine/ui";
 *
 * const Scale = createContext(1);
 * const large = <Scale.Provider value={2}><Hud /></Scale.Provider>;
 * ```
 */
function createContext<Value>(defaultValue: Value): UiContext<Value> {
    return { defaultValue, Provider: (props) => props.children };
}

/**
 * Subscribes a component to the nearest provider of a context.
 *
 * @param reader - The component.
 * @param context - The context.
 * @returns The provider's instance, or undefined when there is none.
 */
function subscribe(reader: UiInstance, context: UiContext<never>): UiInstance | undefined {
    let provider = reader.parent;
    while (provider !== undefined && provider.element.type !== context.Provider) {
        provider = provider.parent;
    }
    if (provider !== undefined) {
        provider.consumers ??= new Set();
        provider.consumers.add(reader);
    }
    return provider;
}

/**
 * Reads a context, and renders the component again when the value changes.
 *
 * @param context - The same context every render.
 * @returns The nearest Provider's value, or the default.
 *
 * @example
 * ```tsx
 * import { useContext } from "@cogs/engine/ui";
 *
 * const scale = useContext(Scale);
 * ```
 */
function useContext<Value>(context: UiContext<Value>): Value {
    const hook = nextHook<UiContextHook>("useContext", (instance) => ({
        kind: "useContext",
        context,
        provider: subscribe(instance, context as unknown as UiContext<never>),
    }));
    if (hook.context !== context) {
        throw new Error("ui: useContext was given another context than in the last render");
    }
    return hook.provider === undefined ? context.defaultValue : (hook.provider.element.props.value as Value);
}

/**
 * Returns a value to keep: a table's entries in a table of its own, anything else as it is.
 *
 * @param value - What a selector returned.
 */
function shallowCopy(value: unknown): unknown {
    return typeof value === "object" && value !== null ? { ...value } : value;
}

/**
 * Reads part of a store, and renders the component again when a check finds that part changed.
 *
 * @param kind - The public hook this is.
 * @param store - The same store every render.
 * @param selector - Returns the part.
 * @returns The part as it is now; a table is a copy, the same one until an entry changes.
 */
function useStore<State, Selected>(kind: UiStoreHook["kind"], store: UiStore<State>, selector: (this: void, state: State) => Selected): Selected {
    const hook = nextHook<UiStoreHook>(kind, (instance) => {
        const created: UiStoreHook = {
            kind,
            instance,
            store,
            selector: selector as UiStoreHook["selector"],
            value: undefined,
        };
        instance.root.readers.add(created);
        return created;
    });
    hook.selector = selector as UiStoreHook["selector"];
    const selected = selector(store.read());
    if (!shallowEqual(hook.value, selected)) {
        hook.value = shallowCopy(selected);
    }
    return hook.value as Selected;
}

/**
 * Has a component render again if what it reads of a store changed. So does a selector that now
 * throws, as what it read may be gone along with the component.
 *
 * @param hook - The component's hook.
 */
function checkStoreHook(hook: UiStoreHook): void {
    let selected: unknown;
    const [failure] = cogs_native.guard(() => {
        selected = hook.selector(hook.store.read());
    });
    if (failure !== undefined || !shallowEqual(hook.value, selected)) {
        hook.instance.root.schedule(hook.instance);
    }
}

/**
 * Returns whether a component has effects waiting to run.
 *
 * @param instance - The component.
 */
function hasPendingEffects(instance: UiInstance): boolean {
    return instance.hooks.some((hook) => hook.kind === "useEffect" && hook.pending !== undefined);
}

/**
 * Undoes a component's effects, each protected so that one failing leaves the rest to run.
 *
 * @param instance - The component.
 * @param label - Names the root in logged errors.
 * @param pendingOnly - Only those about to run again.
 */
function cleanUpEffects(instance: UiInstance, label: string, pendingOnly: boolean): void {
    for (const hook of instance.hooks) {
        if (hook.kind !== "useEffect" || (pendingOnly && hook.pending === undefined)) {
            continue;
        }
        const cleanup = hook.cleanup;
        hook.cleanup = undefined;
        if (cleanup !== undefined) {
            guarded(`${label} effect cleanup`, cleanup);
        }
    }
}

/**
 * Runs a component's waiting effects, in the order it called them.
 *
 * @param instance - The component.
 */
function runEffects(instance: UiInstance): void {
    for (const hook of instance.hooks) {
        if (hook.kind !== "useEffect" || hook.pending === undefined) {
            continue;
        }
        const effect = hook.pending;
        hook.pending = undefined;
        const cleanup = effect();
        hook.cleanup = typeof cleanup === "function" ? (cleanup as UiEffectCleanup) : undefined;
    }
}

/**
 * Ends an unmounted component's hooks: its effects are undone and its contexts and stores forget it.
 *
 * @param instance - The component.
 * @param label - Names the root in logged errors.
 */
function endHooks(instance: UiInstance, label: string): void {
    cleanUpEffects(instance, label, false);
    for (const hook of instance.hooks) {
        if (hook.kind === "useContext") {
            hook.provider?.consumers?.delete(instance);
        } else if ("store" in hook) {
            instance.root.readers.delete(hook);
        }
    }
}

export {
    abandonRender,
    checkStoreHook,
    cleanUpEffects,
    createContext,
    endHooks,
    hasPendingEffects,
    isRendering,
    renderWithHooks,
    runEffects,
    useContext,
    useEffect,
    useMemo,
    useReducer,
    useRef,
    useState,
    useStore,
};
export type { UiContext, UiDependencies, UiEffectCleanup, UiHook, UiRef, UiSetState, UiStoreHook };
