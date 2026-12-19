// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../native.d.ts" />

// A fake of the engine's view, tween, asset, clock and debug natives, for testing view code on
// the headless runner, which registers only log and guard. It keeps just enough state to count
// what is alive and to answer the queries the view and scene code make.

interface FakeNode {
    parent: number;
    children: number[];
    opacity: number;
    visible: boolean;
    layer: number;
    scale: [number, number];
    position: [number, number];
}

type FakeAssetState = "loading" | "ready" | "failed";

/** The fake natives' state, and controls for the test. */
interface FakeNatives {
    /** Live nodes, the two roots not counted. */
    nodeCount(): number;
    /** Live asset scopes made with asset_create_scope. */
    scopeCount(): number;
    /** Asset references all live scopes hold. */
    assetReferences(): number;
    /** A node's opacity, visibility and layer. */
    node(handle: number): Readonly<FakeNode> | undefined;
    /** The nodes under the world or screen root. */
    rootChildren(root: cogs_native.RootName): readonly number[];
    /** Sets the state every asset at a path reports; new paths load as defaultAssetState. */
    setAssetState(path: string, state: FakeAssetState): void;
    /** What assets report until setAssetState says otherwise; "ready" at first. */
    defaultAssetState: FakeAssetState;
    /** Makes a tween or timer inactive, as if it finished. */
    finishTween(tween: number): void;
    /** The pause reasons held. */
    readonly paused: Set<string>;
    /** Each scene stack reported through debug_scene_stack, in order. */
    readonly stacks: string[][];
    /** How many full collections were asked for. */
    collections: number;
    /** Puts back what was in cogs_native before. */
    restore(): void;
}

/**
 * Replaces the view, tween, asset, clock and debug natives with fakes until restore is called.
 * Leaves log and guard alone.
 *
 * @returns The fake's state and controls.
 *
 * @example
 * ```ts
 * import { beforeEach, installFakeNatives } from "@cogs/engine/testing";
 *
 * let fake = installFakeNatives();
 * beforeEach(() => {
 *     fake.restore();
 *     fake = installFakeNatives();
 * });
 * ```
 */
function installFakeNatives(): FakeNatives {
    const table = cogs_native as unknown as Record<string, unknown>;
    const nodes = new Map<number, FakeNode>();
    const scopes = new Map<number, Set<string>>();
    const assetPaths = new Map<number, string>();
    const assetStates = new Map<string, FakeAssetState>();
    const activeTweens = new Set<number>();
    let nextHandle = 1;

    const newNode = (parent: number): number => {
        const handle = nextHandle++;
        nodes.set(handle, {
            parent,
            children: [],
            opacity: 1,
            visible: true,
            layer: 0,
            scale: [1, 1],
            position: [0, 0],
        });
        nodes.get(parent)?.children.push(handle);
        return handle;
    };
    const worldRoot = newNode(0);
    const screenRoot = newNode(0);
    const live = (handle: number): FakeNode => {
        const node = nodes.get(handle);
        if (node === undefined) {
            error(`fake natives: node ${tostring(handle)} is not alive`, 2);
        }
        return node;
    };
    const destroy = (handle: number): void => {
        const node = live(handle);
        for (const child of [...node.children]) {
            destroy(child);
        }
        nodes.delete(handle);
        const parent = nodes.get(node.parent);
        if (parent !== undefined) {
            parent.children = parent.children.filter((child) => child !== handle);
        }
    };
    const load = (path: string, scope: number): number => {
        const held = scopes.get(scope);
        if (held === undefined) {
            error(`fake natives: scope ${tostring(scope)} is not alive`, 2);
        }
        held.add(path);
        const handle = nextHandle++;
        assetPaths.set(handle, path);
        return handle;
    };
    const stateOf = (path: string): FakeAssetState => assetStates.get(path) ?? fake.defaultAssetState;

    const fakes: Record<string, unknown> = {
        node_root: (root: cogs_native.RootName) => (root === "world" ? worldRoot : screenRoot),
        node_create: (parent: number) => {
            live(parent);
            return newNode(parent);
        },
        node_destroy: destroy,
        node_alive: (handle: number) => nodes.has(handle),
        node_set_parent: (handle: number, parent: number) => {
            const node = live(handle);
            const before = nodes.get(node.parent);
            if (before !== undefined) {
                before.children = before.children.filter((child) => child !== handle);
            }
            node.parent = parent;
            live(parent).children.push(handle);
        },
        node_set_position: (handle: number, x: number, y: number) => {
            live(handle).position = [x, y];
        },
        node_set_rotation: (handle: number) => {
            live(handle);
        },
        node_set_scale: (handle: number, x: number, y: number) => {
            live(handle).scale = [x, y];
        },
        node_set_visible: (handle: number, visible: boolean) => {
            live(handle).visible = visible;
        },
        node_set_opacity: (handle: number, opacity: number) => {
            live(handle).opacity = opacity;
        },
        node_set_layer: (handle: number, layer: number) => {
            live(handle).layer = layer;
        },
        node_set_tint: (handle: number) => {
            live(handle);
        },
        node_set_sprite: (handle: number) => {
            live(handle);
        },
        node_set_text: (handle: number) => {
            live(handle);
        },
        node_clear_drawable: (handle: number) => {
            live(handle);
        },
        node_position: (handle: number) => $multi(...live(handle).position),
        node_world_position: (handle: number) => $multi(...live(handle).position),
        node_rotation: (handle: number) => {
            live(handle);
            return 0;
        },
        node_scale: (handle: number) => $multi(...live(handle).scale),
        node_opacity: (handle: number) => live(handle).opacity,
        tween_to: (handle: number) => {
            live(handle);
            const tween = nextHandle++;
            activeTweens.add(tween);
            return tween;
        },
        tween_timer: () => {
            const tween = nextHandle++;
            activeTweens.add(tween);
            return tween;
        },
        tween_cancel: (tween: number) => {
            activeTweens.delete(tween);
        },
        tween_active: (tween: number) => activeTweens.has(tween),
        asset_create_scope: () => {
            const scope = nextHandle++;
            scopes.set(scope, new Set());
            return scope;
        },
        asset_release_scope: (scope: number) => {
            if (!scopes.delete(scope)) {
                error(`fake natives: scope ${tostring(scope)} released twice`, 2);
            }
        },
        asset_load_texture: load,
        asset_load_font: load,
        asset_load_sound: load,
        asset_state: (asset: number) => stateOf(assetPaths.get(asset) ?? ""),
        asset_scope_progress: (scope: number) => {
            const held = scopes.get(scope);
            if (held === undefined) {
                error(`fake natives: scope ${tostring(scope)} is not alive`, 2);
            }
            let ready = 0;
            let failed = 0;
            let loading = 0;
            for (const path of held) {
                const state = stateOf(path);
                if (state === "ready") {
                    ready++;
                } else if (state === "failed") {
                    failed++;
                } else {
                    loading++;
                }
            }
            return $multi(held.size, ready, failed, loading);
        },
        clock_pause: (reason: string) => {
            fake.paused.add(reason);
        },
        clock_resume: (reason: string) => {
            fake.paused.delete(reason);
        },
        clock_paused: (reason?: string) => (reason === undefined ? fake.paused.size > 0 : fake.paused.has(reason)),
        debug_scene_stack: (ids: readonly string[]) => {
            fake.stacks.push([...ids]);
        },
        app_collect_garbage: () => {
            fake.collections++;
        },
    };

    const saved = new Map<string, unknown>();
    for (const [name, fn] of Object.entries(fakes)) {
        saved.set(name, table[name]);
        table[name] = fn;
    }

    const fake: FakeNatives = {
        nodeCount: () => nodes.size - 2,
        scopeCount: () => scopes.size,
        assetReferences: () => {
            let count = 0;
            for (const held of scopes.values()) {
                count += held.size;
            }
            return count;
        },
        node: (handle) => nodes.get(handle),
        rootChildren: (root) => [...live(root === "world" ? worldRoot : screenRoot).children],
        setAssetState: (path, state) => {
            assetStates.set(path, state);
        },
        defaultAssetState: "ready",
        finishTween: (tween) => {
            activeTweens.delete(tween);
        },
        paused: new Set<string>(),
        stacks: [],
        collections: 0,
        restore: () => {
            for (const [name, fn] of saved) {
                table[name] = fn;
            }
        },
    };
    return fake;
}

export { installFakeNatives };
export type { FakeAssetState, FakeNatives };
