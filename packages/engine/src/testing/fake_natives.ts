// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../native.d.ts" />
// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- the same
/// <reference path="../ui/native.d.ts" />

// A fake of the engine's natives, for testing view code on the headless runner, which registers only
// log, guard and report_error. It keeps just enough state to count what is alive and to answer the queries the
// view and scene code make, and can run a game's frames and send ui events.

import { routeUiEvent } from "../ui/events";
import { flushUi, forgetRoots } from "../ui/root";

interface FakeNode {
    parent: number;
    children: number[];
    opacity: number;
    visible: boolean;
    layer: number;
    scale: [number, number];
    position: [number, number];
    size?: [number, number];
    interactive: boolean;
    focusable: boolean;
    inert: boolean;
    scope: boolean;
    /** What node_set_text last gave it. */
    text?: string;
    textSize?: number;
    textAlign?: cogs_native.HorizontalAnchor;
    wrap?: boolean;
    /** Red, green, blue and alpha, as node_set_tint last gave them; white at first. */
    tint: [number, number, number, number];
    /** What node_set_box last gave it. */
    box?: FakeBoxStyle;
    /** What node_set_sprite last gave it; 0 for none. */
    texture?: number;
    /** What node_set_layout last gave it; nothing is laid out by it. */
    layout?: cogs_native.LayoutStyle;
}

/** How a box is drawn, besides its tint. */
interface FakeBoxStyle {
    cornerRadius: number;
    borderWidth: number;
    /** Red, green, blue and alpha. */
    borderColor: [number, number, number, number];
}

/** A node tween as tween_to was asked for it; `to` is its a, b, c and d. */
interface FakeTween {
    node: number;
    property: string;
    to: [number, number, number, number];
    duration: number;
}

/** A sound audio_play was asked for. */
interface FakePlayedSound {
    path: string;
    volume: number;
}

/** A node's position and size. */
interface FakeBox {
    x: number;
    y: number;
    width: number;
    height: number;
}

/** What the fake window reports, in pixels; view_metrics works out the dp. */
interface FakeMetrics {
    pixelWidth: number;
    pixelHeight: number;
    displayScale: number;
    uiScale: number;
    /** Left, top, right and bottom. */
    safeInsets: [number, number, number, number];
}

/** What a test puts in an event; the rest are zeros. */
type FakeEvent = Pick<cogs_native.FrameEvent, "type"> & Partial<cogs_native.FrameEvent>;

/** A frame for the game startGame started: by default no ticks, no events and 1/60 s. */
interface FakeFrame {
    ticks?: number;
    delta?: number;
    events?: readonly FakeEvent[];
}

/** What the game gave the engine's black box, as text. */
interface FakeBlackBox {
    seed: string;
    stateVersion: number;
    realTime: boolean;
    actions: string[];
    devOnly: boolean;
    ticks: number;
    snapshot?: { state: string; ticks: number; logLength: number };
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
    /** The names of the node_set_* and node_clear_* natives called, in order; empty it to start afresh. */
    nodeCalls: string[];
    /** The nodes under the world or screen root. */
    rootChildren(root: cogs_native.RootName): readonly number[];
    /** Gives a node the box a layout would, its position relative to its parent. */
    setBox(handle: number, box: FakeBox): void;
    /** Sets the state every asset at a path reports; new paths load as defaultAssetState. */
    setAssetState(path: string, state: FakeAssetState): void;
    /** What assets report until setAssetState says otherwise; "ready" at first. */
    defaultAssetState: FakeAssetState;
    /** The node tweens started, in order; empty it to start afresh. */
    tweens: FakeTween[];
    /** The sounds played, in order; empty it to start afresh. */
    sounds: FakePlayedSound[];
    /** Makes a tween or timer inactive, as if it finished. */
    finishTween(tween: number): void;
    /** The pause reasons held. */
    readonly paused: Set<string>;
    /** How often clock_step asked for a tick; the fake runs none. */
    clockSteps: number;
    /** Each scene stack reported through debug_scene_stack, in order. */
    readonly stacks: string[][];
    /** The window: 1280x720 at scale 1 at first; change it, then send a resize event. */
    readonly metrics: FakeMetrics;
    /** The focused node, or 0. ui_focus moves it where the engine would; no events are sent. */
    focused: number;
    /** What ui_focus_visible answers; false at first. */
    focusVisible: boolean;
    /** The directions ui_move_focus was asked for, in order; the fake moves nothing. */
    readonly focusMoves: cogs_native.UiDirection[];
    /** The bindings input_set_bindings last gave. */
    bindings: readonly cogs_native.InputBinding[];
    /** Each set of contexts made active, in order. */
    readonly contexts: string[][];
    /** The device input_capture waits on, if any; no events are sent. */
    capturing: string | undefined;
    /** What input_device answers; "keyboard" at first. */
    device: cogs_native.InputDevice;
    /** The actions input_held answers true for. */
    readonly held: Set<string>;
    /** The stored files by name; a backup's ends in ".bak" and one set aside in ".corrupt". */
    readonly files: Map<string, string>;
    /** What app_wall_time answers, in seconds; 1000 at first. */
    wallTime: number;
    /** What audio_set_master_volume last gave; 1 at first. */
    masterVolume: number;
    /** What app_set_fullscreen last asked for; false at first. */
    fullscreen: boolean;
    /** What app_supports answers true for; everything at first. */
    readonly supported: Set<cogs_native.PlatformFeature>;
    /** How many full collections were asked for. */
    collections: number;
    /**
     * Sends a ui event to a node's element and renders what it changed, past any scene transition. An
     * event for the focus (uiNav, uiConfirm, uiCancel) goes to the node if it can be focused, which
     * it then is, else to the top scope.
     */
    fireUi(node: number, type: cogs_native.UiEventType, fields?: Partial<cogs_native.FrameEvent>): void;
    /**
     * Runs one frame of the game startGame started, tweens not finishing by themselves. A
     * backgrounded event has the game write its files first, as in the engine.
     */
    runFrame(frame?: FakeFrame): void;
    /** What a hot reload would carry over from that game: give it to the next fake's `carried`. */
    save(): string;
    /** Has that game write what it has not yet saved, as the engine does before the app closes. */
    flush(): void;
    /** Has that game write a report, as the debug host does; its storage name, or nothing when it was not written. */
    report: cogs_native.ReportFunction;
    /** What the black box holds; nothing until a game starts. */
    blackBox: FakeBlackBox | undefined;
    /** What app_carried_state answers. */
    carried: string | undefined;
    /** What app_crash_report answers next. */
    crashReport: string | undefined;
    /** Whether the game asked to quit. */
    quit: boolean;
    /** Puts back what was in cogs_native before. */
    restore(): void;
}

/**
 * Raises an error unless a storage file name is one the engine takes.
 *
 * @param name - The name.
 */
function checkFileName(name: string): void {
    const [bare] = string.gsub(name, "^[a-z0-9_-]+/", "");
    if (string.match(bare, "^[a-z0-9_-]+%.json$")[0] === undefined) {
        error(`fake natives: '${name}' is not a storage file name`, 3);
    }
}

/**
 * Returns the FNV-1a 64-bit hash of a text as 16 hex digits, as storage_checksum does.
 *
 * @param text - The text.
 */
function checksum(text: string): string {
    let hash = (0xcbf29ce4 << 32) | 0x84222325; // the offset basis, which no TypeScript number holds
    for (let index = 1; index <= text.length; index++) {
        hash = (hash ^ string.byte(text, index)) * 0x100000001b3; // a Lua integer: wraps at 64 bits
    }
    return string.format("%016x", hash);
}

/**
 * Replaces the engine's natives with fakes until restore is called, and forgets every UI mounted
 * before. Leaves log, guard and report_error alone.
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
    const globalScope = 0;
    const scopes = new Map<number, Set<string>>([[globalScope, new Set()]]);
    const assetPaths = new Map<number, string>();
    const assetStates = new Map<string, FakeAssetState>();
    const activeTweens = new Set<number>();
    let nextHandle = 1;
    let gameVersion = "0.0.0";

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
            tint: [1, 1, 1, 1],
            interactive: false,
            focusable: false,
            inert: false,
            scope: false,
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
    /** Returns whether no node from this one up is hidden or inert. */
    const reachable = (handle: number): boolean => {
        for (let node = nodes.get(handle); node !== undefined; node = nodes.get(node.parent)) {
            if (!node.visible || node.inert) {
                return false;
            }
        }
        return true;
    };
    const within = (handle: number, scope: number): boolean =>
        handle === scope || (handle !== 0 && within(nodes.get(handle)?.parent ?? 0, scope));
    /** Returns the scope drawn last, as the engine picks it. */
    const topScope = (): number => {
        let top = 0;
        const visit = (handle: number): void => {
            const node = live(handle);
            if (node.scope && reachable(handle) && node.layer >= (nodes.get(top)?.layer ?? node.layer)) {
                top = handle;
            }
            node.children.forEach((child) => visit(child));
        };
        visit(screenRoot);
        return top;
    };
    const canFocus = (handle: number): boolean => live(handle).focusable && reachable(handle) && within(handle, topScope());
    /** Returns the focused node, which loses the focus once it cannot have it. */
    const focused = (): number => {
        if (fake.focused !== 0 && !canFocus(fake.focused)) {
            fake.focused = 0;
        }
        return fake.focused;
    };
    const makeEvent = (event: FakeEvent): cogs_native.FrameEvent =>
        ({ node: 0, id: 0, touch: false, x: 0, y: 0, worldX: 0, worldY: 0, action: "", ...event }) as cogs_native.FrameEvent;
    let frameFunction: ((batch: cogs_native.FrameBatch) => void) | undefined;
    let saveFunction: (() => string) | undefined;
    let flushFunction: (() => void) | undefined;
    let reportFunction: cogs_native.ReportFunction | undefined;
    const destroy = (handle: number): void => {
        const node = live(handle);
        for (const child of [...node.children]) {
            destroy(child);
        }
        nodes.delete(handle);
        if (fake.focused === handle) {
            fake.focused = 0;
        }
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

    const blackBox = (): FakeBlackBox => fake.blackBox ?? error("fake natives: the black box has not begun", 2);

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
        node_set_interactive: (handle: number, interactive: boolean) => {
            live(handle).interactive = interactive;
        },
        node_set_focusable: (handle: number, focusable: boolean) => {
            live(handle).focusable = focusable;
        },
        node_set_inert: (handle: number, inert: boolean) => {
            live(handle).inert = inert;
        },
        node_set_scope: (handle: number, scope: boolean) => {
            live(handle).scope = scope;
        },
        node_set_opacity: (handle: number, opacity: number) => {
            live(handle).opacity = opacity;
        },
        node_set_layer: (handle: number, layer: number) => {
            live(handle).layer = layer;
        },
        node_set_tint: (handle: number, r: number, g: number, b: number, a: number) => {
            live(handle).tint = [r, g, b, a];
        },
        node_set_size: (handle: number, width?: number, height?: number) => {
            live(handle).size = width === undefined || height === undefined ? undefined : [width, height];
        },
        node_size: (handle: number) => {
            const size = live(handle).size;
            return $multi(size?.[0], size?.[1]);
        },
        node_set_box: (handle: number, cornerRadius: number, borderWidth: number, ...borderColor: [number, number, number, number]) => {
            live(handle).box = { cornerRadius, borderWidth, borderColor };
        },
        node_set_sprite: (handle: number, texture: number) => {
            live(handle).texture = texture;
        },
        node_set_text: (
            handle: number,
            _font: number,
            size: number,
            text: string,
            horizontal: cogs_native.HorizontalAnchor,
            _vertical: cogs_native.VerticalAnchor,
            wrap?: boolean,
        ) => {
            const node = live(handle);
            node.text = text;
            node.textSize = size;
            node.textAlign = horizontal;
            node.wrap = wrap ?? true;
        },
        node_set_layout: (handle: number, style: cogs_native.LayoutStyle) => {
            live(handle).layout = style;
        },
        node_clear_layout: (handle: number) => {
            live(handle).layout = undefined;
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
        view_metrics: () => {
            const { pixelWidth, pixelHeight, displayScale, uiScale, safeInsets } = fake.metrics;
            const [left, top, right, bottom] = safeInsets;
            const scale = displayScale * uiScale;
            return $multi(
                pixelWidth / scale,
                pixelHeight / scale,
                pixelWidth,
                pixelHeight,
                displayScale,
                uiScale,
                left / scale,
                top / scale,
                right / scale,
                bottom / scale,
            );
        },
        ui_set_scale: (scale: number) => {
            fake.metrics.uiScale = Math.max(0.75, Math.min(1.5, scale));
        },
        ui_focus: (handle: number) => {
            if (handle !== 0 && !canFocus(handle)) {
                return false;
            }
            fake.focused = handle;
            return true;
        },
        ui_focused: focused,
        ui_scope: topScope,
        ui_move_focus: (direction: cogs_native.UiDirection) => {
            fake.focusMoves.push(direction);
            return false;
        },
        ui_focus_visible: () => fake.focusVisible,
        tween_to: (handle: number, property: string, a: number, b: number, c: number, d: number, duration: number) => {
            live(handle);
            fake.tweens.push({ node: handle, property, to: [a, b, c, d], duration });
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
        asset_scope: () => globalScope,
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
        audio_play: (sound: number, volume = 1) => {
            fake.sounds.push({ path: assetPaths.get(sound) ?? "", volume });
            return nextHandle++;
        },
        audio_set_master_volume: (volume: number) => {
            fake.masterVolume = volume;
        },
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
        clock_step: () => {
            fake.clockSteps++;
        },
        clock_paused: (reason?: string) => (reason === undefined ? fake.paused.size > 0 : fake.paused.has(reason)),
        input_set_bindings: (bindings: readonly cogs_native.InputBinding[]) => {
            fake.bindings = bindings;
        },
        input_set_contexts: (contexts: readonly string[]) => {
            fake.contexts.push([...contexts]);
        },
        input_capture: (device: string) => {
            fake.capturing = device;
        },
        input_cancel_capture: () => {
            fake.capturing = undefined;
        },
        input_label: (source: string) => `<${source}>`,
        input_device: () => fake.device,
        input_held: (action: string) => fake.held.has(action),
        storage_read: (name: string) => {
            checkFileName(name);
            return fake.files.get(name);
        },
        storage_read_backup: (name: string) => {
            checkFileName(name);
            return fake.files.get(`${name}.bak`);
        },
        storage_write: (name: string, text: string) => {
            checkFileName(name);
            const current = fake.files.get(name);
            if (current !== undefined) {
                fake.files.set(`${name}.bak`, current);
            }
            fake.files.set(name, text);
            return true;
        },
        storage_quarantine: (name: string) => {
            checkFileName(name);
            const current = fake.files.get(name);
            if (current === undefined) {
                return false;
            }
            fake.files.set(`${name}.corrupt`, current);
            fake.files.delete(name);
            return true;
        },
        storage_remove: (name: string) => {
            checkFileName(name);
            fake.files.delete(name);
            fake.files.delete(`${name}.bak`);
            return true;
        },
        storage_list: (folder: string) => {
            const prefix = folder === "" ? "" : `${folder}/`;
            const isInside = (name: string) => name.startsWith(prefix) && !name.slice(prefix.length).includes("/");
            return [...fake.files.keys()].filter((name) => name.endsWith(".json") && isInside(name)).sort();
        },
        storage_checksum: checksum,
        black_box_begin: (seed: string, stateVersion: number, realTime: boolean) => {
            fake.blackBox = { seed, stateVersion, realTime, actions: [], devOnly: false, ticks: 0 };
        },
        black_box_action: (entry: string, devOnly: boolean) => {
            const box = blackBox();
            box.actions.push(entry);
            box.devOnly ||= devOnly;
        },
        black_box_ticks: (ticks: number) => {
            blackBox().ticks = ticks;
        },
        black_box_snapshot: (state: string, ticks: number, logLength: number) => {
            blackBox().snapshot = { state, ticks, logLength };
        },
        debug_scene_stack: (ids: readonly string[]) => {
            fake.stacks.push([...ids]);
        },
        app_collect_garbage: () => {
            fake.collections++;
        },
        app_configure: (_id: string, _title: string, _width: number, _height: number, _tickRate: number, version?: string) => {
            gameVersion = version ?? "0.0.0";
        },
        app_start: (
            frame: (batch: cogs_native.FrameBatch) => void,
            save: () => string,
            flush?: () => void,
            _recover?: (rung: number) => void,
            report?: cogs_native.ReportFunction,
        ) => {
            frameFunction = frame;
            saveFunction = save;
            flushFunction = flush;
            reportFunction = report;
        },
        app_carried_state: () => fake.carried,
        app_quit: () => {
            fake.quit = true;
        },
        app_set_fullscreen: (fullscreen: boolean) => {
            fake.fullscreen = fullscreen;
        },
        app_supports: (feature: cogs_native.PlatformFeature) => fake.supported.has(feature),
        app_crash_report: () => {
            const name = fake.crashReport;
            fake.crashReport = undefined;
            return name;
        },
        app_engine_version: () => "0.0.0-fake",
        app_build_info: (): cogs_native.BuildInfo => ({
            engineVersion: "0.0.0-fake",
            gameVersion,
            configuration: "fake",
            platform: "Fake",
            scriptHash: "0000000000000000",
        }),
        app_wall_time: () => fake.wallTime,
        clock_play_time: () => 0,
    };

    const saved = new Map<string, unknown>();
    for (const [name, fn] of Object.entries(fakes)) {
        saved.set(name, table[name]);
        if (name.startsWith("node_set_") || name.startsWith("node_clear_")) {
            table[name] = (...args: unknown[]) => {
                fake.nodeCalls.push(name);
                (fn as (...args: unknown[]) => void)(...args);
            };
        } else {
            table[name] = fn;
        }
    }

    const fake: FakeNatives = {
        nodeCount: () => nodes.size - 2,
        scopeCount: () => scopes.size - 1,
        assetReferences: () => {
            let count = 0;
            for (const held of scopes.values()) {
                count += held.size;
            }
            return count;
        },
        node: (handle) => nodes.get(handle),
        nodeCalls: [],
        rootChildren: (root) => [...live(root === "world" ? worldRoot : screenRoot).children],
        setBox: (handle, box) => {
            const node = live(handle);
            node.position = [box.x, box.y];
            node.size = [box.width, box.height];
        },
        setAssetState: (path, state) => {
            assetStates.set(path, state);
        },
        defaultAssetState: "ready",
        tweens: [],
        sounds: [],
        finishTween: (tween) => {
            activeTweens.delete(tween);
        },
        paused: new Set<string>(),
        clockSteps: 0,
        stacks: [],
        metrics: { pixelWidth: 1280, pixelHeight: 720, displayScale: 1, uiScale: 1, safeInsets: [0, 0, 0, 0] },
        focused: 0,
        focusVisible: false,
        focusMoves: [],
        bindings: [],
        contexts: [],
        capturing: undefined,
        device: "keyboard",
        held: new Set<string>(),
        files: new Map<string, string>(),
        wallTime: 1000,
        masterVolume: 1,
        fullscreen: false,
        supported: new Set<cogs_native.PlatformFeature>(["fullscreen", "quit"]),
        collections: 0,
        fireUi: (node, type, fields) => {
            if (type === "uiNav" || type === "uiConfirm" || type === "uiCancel") {
                fake.focused = canFocus(node) ? node : 0;
            }
            const event = makeEvent({ type, node: node as cogs_native.NodeHandle, ...fields });
            routeUiEvent(event as cogs_native.FrameEvent & { type: cogs_native.UiEventType });
            flushUi();
        },
        runFrame: ({ ticks = 0, delta = 1 / 60, events = [] } = {}) => {
            if (frameFunction === undefined) {
                error("fake natives: runFrame needs a game started with startGame", 2);
            }
            if (events.some((event) => event.type === "backgrounded")) {
                fake.flush();
            }
            frameFunction({ ticks, alpha: 0, delta, finished: [], finishedCount: 0, events: events.map((event) => makeEvent(event)), eventCount: events.length });
        },
        save: () => saveFunction?.() ?? "",
        flush: () => flushFunction?.(),
        report: (...args) => reportFunction?.(...args),
        blackBox: undefined,
        carried: undefined,
        crashReport: undefined,
        quit: false,
        restore: () => {
            for (const [name, fn] of saved) {
                table[name] = fn;
            }
        },
    };
    forgetRoots();
    return fake;
}

export { installFakeNatives };
export type { FakeAssetState, FakeBlackBox, FakeBox, FakeBoxStyle, FakeEvent, FakeFrame, FakeMetrics, FakeNatives, FakePlayedSound, FakeTween };
