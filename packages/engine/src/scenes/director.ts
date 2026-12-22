// SceneDirector: keeps the scene stack in step with the controller's answer. After every dispatch
// and frame it asks the controller for the scene ids it wants, from the bottom up, and works
// towards that answer by the smallest change: pops above the longest shared bottom, then pushes.
// New scenes load into scopes of their own first, while the old ones stay on screen; the change
// then runs through the arriving (or leaving) scene's transition.

import { guarded } from "../errors/guarded";
import type { AppFrame, AppInputEvent } from "../app/start";
import { clonePlain } from "../game";
import type { GameAction } from "../rules";
import { routeUiEvent } from "../ui/events";
import { UiFocusKeeper } from "../ui/focus";
import type { UiFocusPath } from "../ui/focus";
import { createNode, createSprite, viewMetrics } from "../view";
import type { ViewColor, ViewNode } from "../view";
import { SceneContext } from "./context";
import type { Scene, SceneAssetHandles, SceneAssetSpecs, SceneDefinition, SceneTransition } from "./scene";

/** What a director needs from the app around it. */
interface SceneDirectorOptions<State, Action extends GameAction, Event> {
    /** Every scene the controller may name. */
    scenes: readonly Scene<State, Action, Event>[];
    /** The scene ids wanted now, from the bottom of the stack up. */
    controller: (this: void) => readonly string[];
    /** The game's state, handed to the scenes' hooks. */
    state: (this: void) => State;
    /** Applies a player action, for ctx.dispatch. */
    dispatch: (this: void, action: Action) => boolean;
    /** Where the director's own lines go; the engine's log by default. */
    log?: (this: void, message: string) => void;
    /** View memories saved earlier (eg across a reload), by scene id. */
    viewMemories?: Readonly<Record<string, unknown>>;
    /** Where the focus last was in scenes, saved with their view memories, by scene id. */
    focusPaths?: Readonly<Record<string, UiFocusPath>>;
    /** Builds the first stack with no transition, eg after a hot reload. */
    instantFirstChange?: boolean;
}

type AnyDefinition<State, Action extends GameAction, Event> = SceneDefinition<State, Action, Event, SceneAssetSpecs, unknown>;
type AnyContext<State, Action extends GameAction> = SceneContext<State, Action, SceneAssetSpecs, unknown>;
type AssetHandle = cogs_native.TextureHandle | cogs_native.FontHandle | cogs_native.SoundHandle;

/** One scene the director holds: loading, entered, or kept alive off the stack. */
interface LiveScene<State, Action extends GameAction, Event> {
    definition: AnyDefinition<State, Action, Event>;
    scope: cogs_native.AssetScopeHandle;
    assets: Record<string, AssetHandle>;
    /** Set once it has entered. */
    ctx?: AnyContext<State, Action>;
    suspended: boolean;
    failuresLogged: boolean;
}

/** A transition under way; the change it carries is applied at its midpoint (fade) or start. */
type ActiveTransition<State, Action extends GameAction, Event> =
    | {
          kind: "fade";
          half: number;
          elapsed: number;
          covering: boolean;
          cover: ViewNode;
          keep: number;
          incoming: readonly string[];
          /** The whole answer, to stop retrying it if an enter fails. */
          key: string;
      }
    | {
          kind: "crossfade";
          duration: number;
          elapsed: number;
          leaving: LiveScene<State, Action, Event>[];
          arriving: LiveScene<State, Action, Event>[];
      };

/** How long the old scene shows alone before a loading bar appears, in seconds. */
const LOADING_DELAY = 0.5;
/** Over every scene's nodes: the fade cover and the loading bar. */
const DIRECTOR_LAYER = 1_000_000;
/** Reconciling again after hooks dispatched, at most this many times per call. */
const MAX_PASSES = 8;
/** Dropped while a transition runs; what ends a press or tells of the mouse or focus still arrives. */
const BLOCKED_UI_EVENTS: ReadonlySet<cogs_native.UiEventType> = new Set(["uiPress", "uiClick", "uiOutside", "uiNav", "uiConfirm", "uiCancel"]);
/** What follows a press, for the node pressed. */
const HELD_UI_EVENTS: ReadonlySet<cogs_native.UiEventType> = new Set(["uiRelease", "uiClick", "uiDragStart", "uiDrag", "uiDragEnd"]);
const BLACK: ViewColor = { r: 0, g: 0, b: 0, a: 1 };

/** Runs a game's scenes; startGame makes one when given scenes and a controller. */
class SceneDirector<State, Action extends GameAction, Event> {
    private readonly options: SceneDirectorOptions<State, Action, Event>;
    private readonly definitions = new Map<string, AnyDefinition<State, Action, Event>>();
    private readonly log: (this: void, message: string) => void;
    private readonly stack: LiveScene<State, Action, Event>[] = [];
    private readonly kept = new Map<string, LiveScene<State, Action, Event>>();
    private readonly prepared = new Map<string, LiveScene<State, Action, Event>>();
    private readonly memories = new Map<string, unknown>();
    private readonly focus = new UiFocusKeeper();
    private readonly exitedFocus = new Map<string, UiFocusPath>();
    /** Pointers whose press a transition dropped, by id. */
    private readonly droppedPointers = new Set<number>();
    private transition: ActiveTransition<State, Action, Event> | undefined;
    /** The ids being loaded towards, when they differ from the stack. */
    private target: readonly string[] | undefined;
    private waited = 0;
    private loadingBar: { node: ViewNode; fill: ViewNode } | undefined;
    /** An answer whose enter failed, not retried until the controller's answer changes. */
    private failedAnswer: string | undefined;
    private rejectedAnswer: string | undefined;
    private menuHeld = false;
    private depth = 0;
    private dirty = false;
    private reportedStack = "";
    private activeContexts = "";
    /** Whether the engine's ui actions work. */
    private menuActive = false;
    private skipTransition: boolean;

    /**
     * Creates a director with an empty stack; the first reconcile builds it.
     *
     * @param options - The scenes, controller and app hooks.
     */
    constructor(options: SceneDirectorOptions<State, Action, Event>) {
        this.options = options;
        this.skipTransition = options.instantFirstChange === true;
        this.log = options.log ?? ((message: string) => cogs_native.log(message));
        for (const scene of options.scenes) {
            if (this.definitions.has(scene.id)) {
                this.log(`scenes: "${scene.id}" is defined twice; the first is used`);
            } else {
                this.definitions.set(scene.id, scene.definition);
            }
        }
        for (const [id, memory] of Object.entries(options.viewMemories ?? {})) {
            this.memories.set(id, memory);
        }
        for (const [id, path] of Object.entries(options.focusPaths ?? {})) {
            this.exitedFocus.set(id, path);
        }
    }

    /** The ids on the stack, from the bottom up. */
    get stackIds(): string[] {
        return this.stack.map((live) => live.definition.id);
    }

    /** Whether a transition is running (and input is blocked). */
    get transitioning(): boolean {
        return this.transition !== undefined;
    }

    /** Whether the stack differs from the controller's last answer, eg while assets load. */
    get pending(): boolean {
        return this.target !== undefined || this.transition !== undefined;
    }

    /** The ids of scenes kept alive off the stack. */
    get keptIds(): string[] {
        return [...this.kept.keys()];
    }

    /**
     * Returns every scene's view memory as plain data: what exited scenes left and what the live
     * ones hold now.
     */
    viewMemories(): Record<string, unknown> {
        const result: Record<string, unknown> = {};
        for (const [id, memory] of this.memories) {
            result[id] = memory;
        }
        for (const live of [...this.stack, ...this.kept.values()]) {
            const memory = this.saveMemory(live);
            if (memory !== undefined) {
                result[live.definition.id] = memory;
            }
        }
        return result;
    }

    /** Returns where the focus last was in each scene it was in, as plain data. */
    focusPaths(): Record<string, UiFocusPath> {
        const result: Record<string, UiFocusPath> = {};
        for (const [id, path] of this.exitedFocus) {
            result[id] = path;
        }
        for (const live of [...this.stack, ...this.kept.values()]) {
            const path = this.focusPath(live);
            if (path !== undefined) {
                result[live.definition.id] = path;
            }
        }
        return result;
    }

    /**
     * Asks the controller again and works towards its answer. Called after a dispatch, and at the
     * end of every frame; a call from inside a scene hook is put off until the hook returns.
     */
    reconcile(): void {
        if (this.depth > 0) {
            this.dirty = true;
            return;
        }
        this.depth++;
        try {
            let passes = 0;
            do {
                this.dirty = false;
                this.reconcileOnce();
                passes++;
            } while (this.dirty && this.transition === undefined && passes < MAX_PASSES);
            this.syncPause();
        } finally {
            this.depth--;
        }
    }

    /**
     * Hands an input event to the top scene, unless a transition is running. A resize also refits
     * the fade cover and the loading bar.
     *
     * @param event - The event.
     */
    input(event: AppInputEvent): void {
        if (event.type === "resize") {
            if (this.transition?.kind === "fade") {
                this.transition.cover.setSize({ x: event.width, y: event.height });
            }
            this.hideLoading(); // the next frame that still waits makes it again
        }
        const top = this.stack[this.stack.length - 1];
        const hook = top?.definition.input;
        const ctx = top?.ctx;
        if (this.transition !== undefined || top === undefined || ctx === undefined || hook === undefined) {
            return;
        }
        this.runHook(() => guarded(`scene ${top.definition.id} input`, hook, ctx, event));
    }

    /**
     * Hands a ui event to the component it is for. A transition blocks what the player does, and the
     * rest of a press made during it.
     *
     * @param event - The event.
     */
    uiEvent(event: cogs_native.FrameEvent & { type: cogs_native.UiEventType }): void {
        const { type, id } = event;
        const blocked = this.transition !== undefined && BLOCKED_UI_EVENTS.has(type);
        if (type === "uiPress") {
            if (blocked) {
                this.droppedPointers.add(id);
            } else {
                this.droppedPointers.delete(id);
            }
        }
        if (blocked || (HELD_UI_EVENTS.has(type) && this.droppedPointers.has(id))) {
            return;
        }
        if (type === "uiConfirm") {
            this.focus.remember(); // it may open another scope
        }
        this.runHook(() => routeUiEvent(event, () => this.focus.enterTop((scope) => this.savedFocusPath(scope))));
    }

    /**
     * Moves the focus into a scope that has come on top, eg a scene or a dialog, when the player uses
     * keys or a controller and the "ui" context is active. Called once a frame, after the UI rendered.
     */
    followFocus(): void {
        this.focus.follow(this.menuActive && cogs_native.ui_focus_visible(), (scope) => this.savedFocusPath(scope));
    }

    /**
     * Hands a game event to every scene on the stack, bottom first, through its handler for the
     * event's type.
     *
     * @param event - The event the rules returned.
     */
    gameEvent(event: Event): void {
        const type = (event as { type?: unknown }).type;
        if (typeof type !== "string") {
            return;
        }
        const state = this.options.state();
        for (const live of [...this.stack]) {
            const handlers = live.definition.on as Record<string, ((this: void, ...args: unknown[]) => void) | undefined> | undefined;
            const handler = handlers?.[type];
            const ctx = live.ctx;
            if (handler !== undefined && ctx !== undefined) {
                this.runHook(() => guarded(`scene ${live.definition.id} on ${type}`, handler, ctx, event, state));
            }
        }
    }

    /**
     * Runs a frame: the transition and loading bar, each active scene's update and tasks, then a
     * reconcile.
     *
     * @param frame - The frame's ticks, alpha and real delta.
     */
    frame(frame: AppFrame): void {
        this.depth++;
        try {
            this.advanceTransition(frame.delta);
            this.advanceLoading(frame.delta);
            const state = this.options.state();
            const active = [...this.stack];
            if (this.transition?.kind === "crossfade") {
                active.push(...this.transition.leaving);
            }
            for (const live of active) {
                const ctx = live.ctx;
                if (live.suspended || ctx === undefined) {
                    continue;
                }
                const update = live.definition.update;
                if (update !== undefined) {
                    guarded(`scene ${live.definition.id} update`, update, ctx, state, frame);
                }
                ctx.stepTasks(frame.delta);
            }
        } finally {
            this.depth--;
        }
        this.reconcile();
    }

    /**
     * Exits every scene at once, with no transition: the stack, the kept scenes and anything
     * loading. The nodes, tasks and scopes go; the view memories stay.
     */
    shutdown(): void {
        this.depth++;
        try {
            const transition = this.transition;
            this.transition = undefined;
            if (transition?.kind === "fade") {
                transition.cover.destroy();
            } else if (transition?.kind === "crossfade") {
                transition.leaving.forEach((live) => this.exitScene(live));
            }
            while (this.stack.length > 0) {
                const live = this.stack.pop();
                if (live !== undefined) {
                    this.exitScene(live);
                }
            }
            for (const live of this.kept.values()) {
                this.exitScene(live);
            }
            this.kept.clear();
            this.releasePrepared(new Set());
            this.target = undefined;
            this.hideLoading();
            this.syncPause();
            this.syncContexts();
            this.syncScopes([]);
            this.reportStack();
        } finally {
            this.depth--;
        }
    }

    /** Tries again to enter a scene whose enter failed, with no transition. */
    retryFailed(): void {
        if (this.failedAnswer !== undefined) {
            this.failedAnswer = undefined;
            this.skipTransition = true;
            this.reconcile();
        }
    }

    /**
     * Builds the views of the top scene, or of all of them, again from the game's state: each exits
     * and enters with the assets it has, and keeps its view memory. A transition under way ends at
     * once, and an enter that failed before is tried again.
     *
     * @param scope - Which scenes; "all" also drops the ones kept alive off the stack.
     */
    rebuild(scope: "top" | "all"): void {
        const failedBefore = this.failedAnswer !== undefined;
        if (scope === "top" && failedBefore) {
            this.retryFailed(); // the scene wanted on top is not there to rebuild
            return;
        }
        this.depth++;
        try {
            this.advanceTransition(math.huge);
            this.advanceTransition(math.huge); // a fade has two halves
            if (scope === "all") {
                this.kept.forEach((live) => {
                    this.exitScene(live);
                });
                this.kept.clear();
            }
            const key = this.stackIds.join("\n");
            const rebuilt = this.stack.splice(scope === "all" ? 0 : Math.max(0, this.stack.length - 1));
            for (const live of [...rebuilt].reverse()) {
                this.closeView(live);
                this.prepared.set(live.definition.id, live);
            }
            this.failedAnswer = undefined;
            this.enterAll(rebuilt.map((live) => live.definition.id), key, 1);
            this.settleStack();
        } finally {
            this.depth--;
        }
        this.skipTransition ||= failedBefore;
        this.reconcile();
    }

    /** Exits every scene and forgets what they remember, for a game that starts again from its menu. */
    reset(): void {
        this.shutdown();
        this.memories.clear();
        this.exitedFocus.clear();
        this.failedAnswer = undefined;
        this.skipTransition = true;
    }

    /** One pass: read the controller and start, or keep waiting on, the change it asks for. */
    private reconcileOnce(): void {
        if (this.transition !== undefined) {
            return;
        }
        const answer = this.ask();
        const current = this.stackIds;
        if (answer === undefined || sameIds(answer, current)) {
            if (answer !== undefined) {
                this.failedAnswer = undefined;
            }
            this.target = undefined;
            this.waited = 0;
            this.hideLoading();
            this.preloadNext(new Set());
            return;
        }
        const key = answer.join("\n");
        if (key === this.failedAnswer) {
            return;
        }
        this.failedAnswer = undefined;
        if (this.target === undefined || !sameIds(this.target, answer)) {
            this.target = answer;
        }
        let keep = 0;
        while (keep < current.length && keep < answer.length && current[keep] === answer[keep]) {
            keep++;
        }
        const incoming = answer.slice(keep);
        for (const id of incoming) {
            if (!this.kept.has(id) && !this.prepared.has(id)) {
                this.prepare(id);
            }
        }
        this.preloadNext(new Set(incoming));
        if (!incoming.every((id) => this.kept.has(id) || this.loaded(id))) {
            return;
        }
        this.target = undefined;
        this.waited = 0;
        this.hideLoading();
        this.beginChange(keep, incoming, key);
        // once more, so the new stack's preloads start (a transition stops the loop until it ends)
        this.dirty = true;
    }

    /** Calls the controller, protected, and checks its answer names known scenes once each. */
    private ask(): readonly string[] | undefined {
        let answer: readonly string[] | undefined;
        const controller = this.options.controller;
        const ok = guarded("scene controller", () => {
            answer = controller();
        });
        if (!ok || answer === undefined) {
            return undefined;
        }
        const key = answer.join("\n");
        const unknownId = answer.find((id) => !this.definitions.has(id));
        const repeated = answer.find((id, index) => answer?.indexOf(id) !== index);
        if (unknownId !== undefined || repeated !== undefined) {
            if (this.rejectedAnswer !== key) {
                this.rejectedAnswer = key;
                const reason = unknownId !== undefined ? `no scene "${unknownId}"` : `"${repeated ?? ""}" twice`;
                this.log(`scene controller: ${reason} in [${answer.join(", ")}]; the stack is left as it is`);
            }
            return undefined;
        }
        this.rejectedAnswer = undefined;
        return answer;
    }

    /**
     * Starts loading a scene's declared assets into a new scope of its own.
     *
     * @param id - The scene.
     */
    private prepare(id: string): void {
        const definition = this.definitions.get(id);
        if (definition === undefined) {
            return;
        }
        const scope = cogs_native.asset_create_scope();
        const assets: Record<string, AssetHandle> = {};
        for (const [name, spec] of Object.entries(definition.assets ?? {})) {
            if ("texture" in spec) {
                assets[name] = cogs_native.asset_load_texture(spec.texture, scope);
            } else if ("font" in spec) {
                assets[name] = cogs_native.asset_load_font(spec.font, scope);
            } else {
                assets[name] = cogs_native.asset_load_sound(spec.sound, scope);
            }
        }
        this.prepared.set(id, { definition, scope, assets, suspended: false, failuresLogged: false });
    }

    /**
     * Returns whether a prepared scene's assets have all finished loading, ready or failed; logs
     * the failures once.
     *
     * @param id - The scene.
     */
    private loaded(id: string): boolean {
        const live = this.prepared.get(id);
        if (live === undefined) {
            return false;
        }
        const [, , failed, loading] = cogs_native.asset_scope_progress(live.scope);
        if (loading > 0) {
            return false;
        }
        if (failed > 0 && !live.failuresLogged) {
            live.failuresLogged = true;
            this.log(`scene ${id}: ${tostring(failed)} asset(s) failed to load; entering without them`);
        }
        return true;
    }

    /**
     * Starts loading what the stack's scenes name in preload, and releases prepared scenes that
     * neither the change under way nor a preload wants any more.
     *
     * @param incoming - The ids the current change will enter.
     */
    private preloadNext(incoming: ReadonlySet<string>): void {
        const wanted = new Set(incoming);
        for (const live of this.stack) {
            for (const id of live.definition.preload ?? []) {
                if (this.definitions.has(id) && !this.kept.has(id) && !this.stack.some((other) => other.definition.id === id)) {
                    wanted.add(id);
                    if (!this.prepared.has(id)) {
                        this.prepare(id);
                    }
                }
            }
        }
        this.releasePrepared(wanted);
    }

    /**
     * Releases the scopes of prepared scenes not in wanted.
     *
     * @param wanted - The ids to keep.
     */
    private releasePrepared(wanted: ReadonlySet<string>): void {
        for (const [id, live] of [...this.prepared]) {
            if (!wanted.has(id)) {
                this.prepared.delete(id);
                cogs_native.asset_release_scope(live.scope);
            }
        }
    }

    /**
     * Starts the change from the stack to its first keep scenes plus incoming, through the
     * transition of the top arriving scene, or of the top leaving one when nothing arrives.
     *
     * @param keep - How many scenes at the bottom stay.
     * @param incoming - The ids to push above them, bottom first.
     * @param key - The answer, to stop retrying it if an enter fails.
     */
    private beginChange(keep: number, incoming: readonly string[], key: string): void {
        const topIncoming = incoming[incoming.length - 1];
        const deciding =
            topIncoming !== undefined
                ? (this.kept.get(topIncoming)?.definition ?? this.prepared.get(topIncoming)?.definition)
                : this.stack[this.stack.length - 1]?.definition;
        const transition: SceneTransition = (this.skipTransition ? undefined : deciding?.transition) ?? { kind: "none" };
        this.skipTransition = false;
        if (transition.kind === "fade") {
            const { width, height } = viewMetrics();
            const cover = createNode("screen", { opacity: 0, layer: DIRECTOR_LAYER });
            cover.setSize({ x: width, y: height });
            cover.setSprite({ tint: transition.color ?? BLACK });
            this.transition = { kind: "fade", half: transition.duration / 2, elapsed: 0, covering: true, cover, keep, incoming, key };
            return;
        }
        if (transition.kind === "crossfade") {
            const leaving = this.stack.splice(keep);
            const arriving = this.enterAll(incoming, key, 0);
            this.settleStack(leaving);
            this.transition = { kind: "crossfade", duration: transition.duration, elapsed: 0, leaving, arriving };
            return;
        }
        this.applyChange(keep, incoming, key);
    }

    /**
     * Pops down to keep scenes, then enters incoming above them.
     *
     * @param keep - How many scenes at the bottom stay.
     * @param incoming - The ids to push, bottom first.
     * @param key - The answer, to stop retrying it if an enter fails.
     */
    private applyChange(keep: number, incoming: readonly string[], key: string): void {
        const leaving = this.stack.splice(keep);
        for (let index = leaving.length - 1; index >= 0; index--) {
            const live = leaving[index];
            if (live !== undefined) {
                this.leave(live);
            }
        }
        this.enterAll(incoming, key, 1);
        this.settleStack();
    }

    /**
     * Pushes each id in turn: a kept scene resumes, any other enters. Stops at the first enter
     * that fails, since what comes above it was meant to sit on it.
     *
     * @param incoming - The ids, bottom first.
     * @param key - The answer, to stop retrying it if an enter fails.
     * @param opacity - The arriving scenes' starting opacity.
     * @returns The scenes that arrived.
     */
    private enterAll(incoming: readonly string[], key: string, opacity: number): LiveScene<State, Action, Event>[] {
        const arrived: LiveScene<State, Action, Event>[] = [];
        for (const id of incoming) {
            const live = this.push(id, opacity);
            if (live === undefined) {
                this.failedAnswer = key;
                break;
            }
            arrived.push(live);
        }
        return arrived;
    }

    /**
     * Puts a scene on top of the stack, suspending the one beneath.
     *
     * @param id - The scene.
     * @param opacity - Its roots' starting opacity.
     * @returns The scene, or nothing when its enter failed.
     */
    private push(id: string, opacity: number): LiveScene<State, Action, Event> | undefined {
        const below = this.stack[this.stack.length - 1];
        if (below !== undefined) {
            this.suspend(below);
        }
        const kept = this.kept.get(id);
        if (kept?.ctx !== undefined) {
            this.kept.delete(id);
            kept.ctx.world.setVisible(true);
            kept.ctx.screen.setVisible(true);
            kept.ctx.world.opacity = opacity;
            kept.ctx.screen.opacity = opacity;
            this.stack.push(kept);
            this.resume(kept);
            return kept;
        }
        const live = this.prepared.get(id);
        if (live === undefined) {
            return undefined;
        }
        this.prepared.delete(id);
        const definition = live.definition;
        const world = createNode("world", { opacity });
        const screen = createNode("screen", { opacity });
        const ctx: AnyContext<State, Action> = new SceneContext(
            {
                id,
                assets: live.assets as SceneAssetHandles<SceneAssetSpecs>,
                memory: this.startingMemory(definition),
                state: this.options.state,
                dispatch: this.options.dispatch,
            },
            world,
            screen,
        );
        live.ctx = ctx;
        live.suspended = false;
        this.stack.push(live);
        const enter = definition.enter;
        if (enter === undefined || guarded(`scene ${id} enter`, enter, ctx, this.options.state())) {
            return live;
        }
        this.stack.pop();
        ctx.cancelTasks();
        ctx.destroyView();
        cogs_native.asset_release_scope(live.scope);
        this.log(`scene ${id}: enter failed, so the scene was removed and the stack left below it`);
        return undefined;
    }

    /**
     * Returns a copy of the scene's saved view memory, or its starting value.
     *
     * @param definition - The scene.
     */
    private startingMemory(definition: AnyDefinition<State, Action, Event>): unknown {
        const saved = this.memories.get(definition.id);
        if (saved !== undefined) {
            return clonePlain(saved);
        }
        const initial = definition.viewMemory;
        if (initial === undefined) {
            return undefined;
        }
        let memory: unknown;
        guarded(`scene ${definition.id} viewMemory`, () => {
            memory = initial();
        });
        return memory;
    }

    /**
     * Takes a plain-data copy of a scene's view memory; memory that is not plain data is logged
     * and dropped.
     *
     * @param live - The scene.
     */
    private saveMemory(live: LiveScene<State, Action, Event>): unknown {
        const memory = live.ctx?.memory;
        if (memory === undefined) {
            return undefined;
        }
        let copy: unknown;
        const [failure] = cogs_native.guard(() => {
            copy = clonePlain(memory, `scene ${live.definition.id} viewMemory`);
        });
        if (failure !== undefined) {
            this.log(`scene ${live.definition.id}: view memory not kept: ${failure}`);
            return undefined;
        }
        return copy;
    }

    /**
     * Suspends a scene on the stack if it is not already: its update, input and tasks stop.
     *
     * @param live - The scene.
     */
    private suspend(live: LiveScene<State, Action, Event>): void {
        if (live.suspended || live.ctx === undefined) {
            return;
        }
        live.suspended = true;
        const hook = live.definition.suspend;
        if (hook !== undefined) {
            guarded(`scene ${live.definition.id} suspend`, hook, live.ctx);
        }
    }

    /**
     * Resumes a suspended scene.
     *
     * @param live - The scene.
     */
    private resume(live: LiveScene<State, Action, Event>): void {
        if (!live.suspended || live.ctx === undefined) {
            return;
        }
        live.suspended = false;
        const hook = live.definition.resume;
        if (hook !== undefined) {
            guarded(`scene ${live.definition.id} resume`, hook, live.ctx);
        }
    }

    /**
     * Takes a scene off the stack: a keep-alive one is suspended and hidden, any other exits.
     *
     * @param live - The scene.
     */
    private leave(live: LiveScene<State, Action, Event>): void {
        const ctx = live.ctx;
        if (live.definition.keepAlive === true && ctx !== undefined) {
            this.suspend(live);
            ctx.world.setVisible(false);
            ctx.screen.setVisible(false);
            this.kept.set(live.definition.id, live);
            return;
        }
        this.exitScene(live);
    }

    /**
     * Ends a scene: its tasks stop, its exit hook runs, its view memory is kept, its nodes are
     * destroyed and its assets released.
     *
     * @param live - The scene.
     */
    private exitScene(live: LiveScene<State, Action, Event>): void {
        this.closeView(live);
        cogs_native.asset_release_scope(live.scope);
    }

    /**
     * Ends a scene but keeps its assets, so that it can enter again at once.
     *
     * @param live - The scene.
     */
    private closeView(live: LiveScene<State, Action, Event>): void {
        const ctx = live.ctx;
        if (ctx !== undefined) {
            ctx.cancelTasks();
            const hook = live.definition.exit;
            if (hook !== undefined) {
                guarded(`scene ${live.definition.id} exit`, hook, ctx);
            }
            const memory = this.saveMemory(live);
            if (memory !== undefined) {
                this.memories.set(live.definition.id, memory);
            }
            const path = this.focusPath(live);
            if (path !== undefined) {
                this.exitedFocus.set(live.definition.id, path);
            }
            ctx.destroyView();
            live.ctx = undefined;
        }
    }

    /**
     * Returns where the focus last was in a scene, if anywhere.
     *
     * @param live - The scene.
     */
    private focusPath(live: LiveScene<State, Action, Event>): UiFocusPath | undefined {
        return live.ctx === undefined ? undefined : this.focus.path(live.ctx.screen.handle);
    }

    /**
     * Returns where the focus was in the top scene when it last exited, if the scope is that scene's.
     *
     * @param scope - The top scope's node.
     */
    private savedFocusPath(scope: number): UiFocusPath | undefined {
        const top = this.stack[this.stack.length - 1];
        return top?.ctx?.screen.handle === scope ? this.exitedFocus.get(top.definition.id) : undefined;
    }

    /**
     * After a change: the top scene runs, the menu pause, contexts and scopes match the stack, which is
     * reported.
     *
     * @param leaving - Scenes off the stack that are still shown.
     */
    private settleStack(leaving: readonly LiveScene<State, Action, Event>[] = []): void {
        const top = this.stack[this.stack.length - 1];
        if (top !== undefined) {
            this.resume(top);
        }
        this.syncPause();
        this.syncContexts();
        this.syncScopes(leaving);
        this.reportStack();
    }

    /**
     * Holds the clock's menu reason exactly while an overlay is on the stack, or the stack is empty
     * with its first scenes on the way, so no tick runs before a scene can show it.
     */
    private syncPause(): void {
        const arriving = this.stack.length === 0 && this.pending;
        const wanted = arriving || this.stack.some((live) => live.definition.overlay === true);
        if (wanted && !this.menuHeld) {
            cogs_native.clock_pause("menu");
        } else if (!wanted && this.menuHeld) {
            cogs_native.clock_resume("menu");
        }
        this.menuHeld = wanted;
    }

    /** Activates the top scene's contexts, and those lower scenes keep active, when the set changes. */
    private syncContexts(): void {
        const wanted = new Set<string>();
        this.stack.forEach((live, index) => {
            if (index === this.stack.length - 1 || live.definition.contextsStayActive === true) {
                live.definition.contexts?.forEach((context) => wanted.add(context));
            }
        });
        this.menuActive = wanted.has("ui");
        const names = [...wanted].sort();
        const key = names.join("\n");
        if (key !== this.activeContexts) {
            this.activeContexts = key;
            cogs_native.input_set_contexts(names);
        }
    }

    /**
     * Makes the top scene the scope that takes pointers and focus, and everything under the topmost
     * overlay inert.
     *
     * @param leaving - Scenes off the stack that are still shown, inert too.
     */
    private syncScopes(leaving: readonly LiveScene<State, Action, Event>[]): void {
        let inert = false;
        for (let index = this.stack.length - 1; index >= 0; index--) {
            const live = this.stack[index];
            if (live !== undefined) {
                setSceneInput(live, index === this.stack.length - 1, inert);
                inert ||= live.definition.overlay === true;
            }
        }
        leaving.forEach((live) => setSceneInput(live, false, true));
    }

    /** Tells the engine the stack's ids when they change, for the exit report. */
    private reportStack(): void {
        const ids = this.stackIds;
        const key = ids.join("\n");
        if (key !== this.reportedStack) {
            this.reportedStack = key;
            cogs_native.debug_scene_stack(ids);
        }
    }

    /**
     * Moves the running transition on by a frame, applying its change when it is due.
     *
     * @param delta - Real seconds.
     */
    private advanceTransition(delta: number): void {
        const transition = this.transition;
        if (transition === undefined) {
            return;
        }
        transition.elapsed += delta;
        if (transition.kind === "fade") {
            const progress = transition.half > 0 ? Math.min(1, transition.elapsed / transition.half) : 1;
            transition.cover.opacity = transition.covering ? progress : 1 - progress;
            if (progress < 1) {
                return;
            }
            if (transition.covering) {
                transition.covering = false;
                transition.elapsed = 0;
                this.applyChange(transition.keep, transition.incoming, transition.key);
                // the change happened behind the cover: a good moment for a full collection
                cogs_native.app_collect_garbage();
                return;
            }
            transition.cover.destroy();
            this.transition = undefined;
            return;
        }
        const progress = transition.duration > 0 ? Math.min(1, transition.elapsed / transition.duration) : 1;
        for (const live of transition.arriving) {
            setSceneOpacity(live, progress);
        }
        for (const live of transition.leaving) {
            setSceneOpacity(live, 1 - progress);
        }
        if (progress < 1) {
            return;
        }
        this.transition = undefined;
        for (let index = transition.leaving.length - 1; index >= 0; index--) {
            const live = transition.leaving[index];
            if (live !== undefined) {
                setSceneOpacity(live, 1);
                this.leave(live);
            }
        }
        this.settleStack();
    }

    /**
     * Counts how long the change has waited on loading, and shows a loading bar once it has
     * waited long enough.
     *
     * @param delta - Real seconds.
     */
    private advanceLoading(delta: number): void {
        const target = this.target;
        if (target === undefined || this.transition !== undefined) {
            return;
        }
        this.waited += delta;
        if (this.waited < LOADING_DELAY) {
            return;
        }
        let total = 0;
        let settled = 0;
        for (const live of this.prepared.values()) {
            if (target.includes(live.definition.id)) {
                const [count, ready, failed] = cogs_native.asset_scope_progress(live.scope);
                total += count;
                settled += ready + failed;
            }
        }
        const bar = this.loadingBar ?? this.showLoading();
        bar.fill.scale = { x: total > 0 ? settled / total : 0, y: 1 };
    }

    /** Creates the loading bar: a dark track with a light fill along the bottom of the screen. */
    private showLoading(): { node: ViewNode; fill: ViewNode } {
        const { width, height } = viewMetrics();
        const barWidth = Math.floor(width / 3);
        const node = createNode("screen", {
            position: { x: Math.floor((width - barWidth) / 2), y: height - 48 },
            layer: DIRECTOR_LAYER,
        });
        createSprite(node, { size: { x: barWidth, y: 8 }, pivot: { x: 0, y: 0.5 }, tint: { r: 0.1, g: 0.1, b: 0.12, a: 0.8 }, layer: DIRECTOR_LAYER });
        const fill = createSprite(node, {
            size: { x: barWidth, y: 8 },
            pivot: { x: 0, y: 0.5 },
            tint: { r: 0.9, g: 0.9, b: 0.92, a: 1 },
            scale: { x: 0, y: 1 },
            layer: DIRECTOR_LAYER + 1,
        });
        this.loadingBar = { node, fill };
        return this.loadingBar;
    }

    /** Removes the loading bar, if shown. */
    private hideLoading(): void {
        this.loadingBar?.node.destroy();
        this.loadingBar = undefined;
    }

    /**
     * Runs a scene hook with reconciles put off until it returns, then reconciles if it asked to.
     *
     * @param call - Calls the hook.
     */
    private runHook(call: () => void): void {
        this.depth++;
        try {
            call();
        } finally {
            this.depth--;
        }
        if (this.dirty && this.depth === 0) {
            this.reconcile();
        }
    }
}

/**
 * Sets the opacity of both of a scene's roots.
 *
 * @param live - The scene.
 * @param opacity - 0 to 1.
 */
function setSceneOpacity<State, Action extends GameAction, Event>(live: LiveScene<State, Action, Event>, opacity: number): void {
    if (live.ctx !== undefined) {
        live.ctx.world.opacity = opacity;
        live.ctx.screen.opacity = opacity;
    }
}

/**
 * Sets what input can reach a scene.
 *
 * @param live - The scene.
 * @param scope - Whether it confines pointers and focus to itself.
 * @param inert - Whether to keep both off it.
 */
function setSceneInput<State, Action extends GameAction, Event>(live: LiveScene<State, Action, Event>, scope: boolean, inert: boolean): void {
    if (live.ctx !== undefined) {
        const { world, screen } = live.ctx;
        cogs_native.node_set_scope(screen.handle, scope);
        cogs_native.node_set_inert(screen.handle, inert);
        cogs_native.node_set_inert(world.handle, inert);
    }
}

/**
 * Returns whether two id lists match entry for entry.
 *
 * @param left - One list.
 * @param right - The other.
 */
function sameIds(left: readonly string[], right: readonly string[]): boolean {
    return left.length === right.length && left.every((id, index) => right[index] === id);
}

export { SceneDirector };
export type { SceneDirectorOptions };
