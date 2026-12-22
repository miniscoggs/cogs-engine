// defineScene and definePrefab: what a game writes to describe one scene of its view, typed from
// the game it draws. The scene director (director.ts) runs them.

import type { Game, GameAction } from "../rules";
import type { AppFrame, AppInputEvent } from "../app/start";
import type { ViewColor, ViewNode, ViewParent } from "../view";
import type { SceneContext } from "./context";

/** One asset a scene declares: a texture, an MSDF font or a sound, by path without extension. */
type SceneAssetSpec = { texture: string } | { font: string } | { sound: string };

/** A scene's declared assets, by the name the scene reads them under. */
type SceneAssetSpecs = Readonly<Record<string, SceneAssetSpec>>;

/** The handles a scene's assets load as, under the names it declared. */
type SceneAssetHandles<Specs> = {
    readonly [Name in keyof Specs]: Specs[Name] extends { texture: string }
        ? cogs_native.TextureHandle
        : Specs[Name] extends { font: string }
          ? cogs_native.FontHandle
          : cogs_native.SoundHandle;
};

/** The event types of a game's event union, for typing handlers; none when events have no type. */
type SceneEventType<Event> = Event extends { type: infer Type extends string } ? Type : never;

/**
 * How a scene arrives, or leaves when it is popped: at once, through a colour (the change happens
 * behind it, with a full garbage collection), or by fading one into the other. Each runs on real
 * time with input blocked.
 */
type SceneTransition =
    | { kind: "none" }
    | { kind: "fade"; /** Seconds in all, half to cover and half to uncover. */ duration: number; color?: ViewColor }
    | { kind: "crossfade"; /** Seconds. */ duration: number };

/** Handlers for a game's events, one per event type, each given its own member of the union. */
type SceneEventHandlers<State, Action extends GameAction, Event, Assets, Memory> = {
    readonly [Type in SceneEventType<Event>]?: (
        this: void,
        ctx: SceneContext<State, Action, Assets, Memory>,
        event: Extract<Event, { type: Type }>,
        state: State,
    ) => void;
};

/** A scene: its assets, its hooks and how it comes and goes. See {@link defineScene}. */
interface SceneDefinition<
    State,
    Action extends GameAction,
    Event,
    Assets extends SceneAssetSpecs,
    Memory,
    Context extends string = string,
> {
    /** The id the controller names it by. */
    id: string;
    /** Loaded into the scene's own asset scope before it enters, and released after it exits. */
    assets?: Assets;
    /**
     * The starting value of the scene's view memory: small plain data (eg a scroll position) kept
     * when the scene exits and handed back the next time it enters.
     */
    viewMemory?: (this: void) => Memory;
    /** Builds the scene's view under ctx.world and ctx.screen. */
    enter?: (this: void, ctx: SceneContext<State, Action, Assets, Memory>, state: State) => void;
    /** Once a frame while the scene is not suspended, after the frame's ticks, eg to place nodes. */
    update?: (this: void, ctx: SceneContext<State, Action, Assets, Memory>, state: State, frame: AppFrame) => void;
    /** The game's events, delivered to every scene on the stack, suspended or not. */
    on?: SceneEventHandlers<State, Action, Event, Assets, Memory>;
    /**
     * The controls' contexts whose actions work while the scene is on top, and "ui" for a menu;
     * none by default.
     */
    contexts?: readonly Context[];
    /** Keep the contexts active under other scenes too, whose input hook then gets the actions. */
    contextsStayActive?: boolean;
    /** Input and window events, only while the scene is on top and no transition runs. */
    input?: (this: void, ctx: SceneContext<State, Action, Assets, Memory>, event: AppInputEvent) => void;
    /** Another scene was pushed over this one: its update, input and tasks stop until resume. */
    suspend?: (this: void, ctx: SceneContext<State, Action, Assets, Memory>) => void;
    /** The scenes over this one were popped. */
    resume?: (this: void, ctx: SceneContext<State, Action, Assets, Memory>) => void;
    /** Just before the scene's nodes are destroyed and its assets released. */
    exit?: (this: void, ctx: SceneContext<State, Action, Assets, Memory>) => void;
    /**
     * Keep the scene, hidden and suspended, when it leaves the stack, and bring it back as it was
     * (through resume, not enter) when it returns. Its assets stay loaded meanwhile.
     */
    keepAlive?: boolean;
    /** Scenes likely to come next, whose assets start loading once this scene is on the stack. */
    preload?: readonly string[];
    /** How the scene arrives, and leaves when popped. Default none. */
    transition?: SceneTransition;
    /**
     * An overlay holds the clock's `menu` pause reason while it is on the stack. The director also
     * holds it while an empty stack waits for its first scenes.
     */
    overlay?: boolean;
}

/** A scene as defineScene returns it, for startGame's scene list. */
interface Scene<State, Action extends GameAction, Event, Context extends string = string> {
    readonly id: string;
    /** The contexts it names, which startGame checks against the game's controls. */
    readonly contexts: readonly Context[];
    /** The definition with its asset and memory types erased; read by the director only. */
    readonly definition: SceneDefinition<State, Action, Event, SceneAssetSpecs, unknown>;
}

/**
 * Defines a scene of a game's view. The game is passed for its types only: the scene's hooks get
 * its state, dispatch its actions and handle its events by type.
 *
 * Everything the scene creates under ctx.world and ctx.screen is destroyed when it exits, and its
 * declared assets are loaded into a scope of its own before it enters. Layers are absolute within
 * a root, so a scene meant to draw over another (eg an overlay) uses higher layers.
 *
 * @param game - The game whose state the scene draws.
 * @param definition - The scene; see {@link SceneDefinition}.
 * @returns The scene, for startGame's scenes.
 *
 * @example
 * ```ts
 * import { createSprite, defineScene, log } from "@cogs/engine";
 *
 * import { catcher } from "../rules/catcher";
 *
 * export const gameplay = defineScene(catcher, {
 *     id: "gameplay",
 *     assets: { cog: { texture: "sprites/cog" } },
 *     transition: { kind: "fade", duration: 0.4 },
 *     enter: (ctx) => {
 *         createSprite(ctx.world, { texture: ctx.assets.cog, size: { x: 64, y: 64 } });
 *     },
 *     on: {
 *         cogCaught: (ctx, event) => log(`caught cog ${event.id}`),
 *     },
 * });
 * ```
 */
function defineScene<
    State,
    Action extends GameAction,
    Event,
    Observation,
    Player,
    Assets extends SceneAssetSpecs = Record<never, SceneAssetSpec>,
    Memory = undefined,
    Context extends string = never,
>(
    game: Game<State, Action, Event, Observation, Player>,
    definition: SceneDefinition<State, Action, Event, Assets, Memory, Context>,
): Scene<State, Action, Event, Context> {
    // the game carries the types; nothing reads it at run time
    void game;
    return {
        id: definition.id,
        contexts: definition.contexts ?? [],
        definition: definition as unknown as SceneDefinition<State, Action, Event, SceneAssetSpecs, unknown>,
    };
}

/** What every prefab returns: its top node, which the prefab's caller may move or destroy. */
interface PrefabResult {
    node: ViewNode;
}

/**
 * A reusable piece of view: builds nodes under a parent from properties, inside a scene so they
 * die with it, and returns its top node with any methods it offers.
 */
type Prefab<Props, Result extends PrefabResult> = (
    this: void,
    // the prefab may run in any scene, so it cannot dispatch or read the scene's assets
    ctx: SceneContext<unknown, never, unknown, unknown>,
    parent: ViewParent,
    props: Props,
) => Result;

/**
 * Defines a prefab: a typed function, not registered anywhere, so calling it is the whole API.
 *
 * @param build - Builds the nodes and returns the top one with any methods.
 * @returns The same function, typed as a prefab.
 *
 * @example
 * ```ts
 * import { createSprite, definePrefab } from "@cogs/engine";
 *
 * export const badge = definePrefab((ctx, parent, props: { size: number }) => {
 *     const node = createSprite(parent, { size: { x: props.size, y: props.size } });
 *     return { node, pulse: () => node.tween({ scale: { x: 1.2, y: 1.2 } }, { duration: 0.1 }) };
 * });
 * ```
 */
function definePrefab<Props, Result extends PrefabResult>(build: Prefab<Props, Result>): Prefab<Props, Result> {
    return build;
}

export { definePrefab, defineScene };
export type {
    Prefab,
    PrefabResult,
    Scene,
    SceneAssetHandles,
    SceneAssetSpec,
    SceneAssetSpecs,
    SceneDefinition,
    SceneEventHandlers,
    SceneEventType,
    SceneTransition,
};
