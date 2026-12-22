import { startGame } from "../app/start";
import { defineControls } from "../controls";
import { defineGame } from "../rules";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { createSprite, viewMetrics, ViewNode } from "../view";
import { SceneDirector } from "./director";
import { definePrefab, defineScene } from "./scene";
import type { Scene, SceneDefinition, SceneAssetSpecs } from "./scene";

// A tiny turn-based game, for the scenes' types: a counter and the events it raises.
interface CounterState {
    count: number;
}
type CounterAction = { type: "bump" } | { type: "reset" };
type CounterEvent = { type: "bumped"; count: number } | { type: "wasReset" };

const counter = defineGame({
    stateVersion: 1,
    initial: (): CounterState => ({ count: 0 }),
    apply: (state: CounterState, action: CounterAction): CounterEvent[] => {
        if (action.type === "bump") {
            state.count++;
            return [{ type: "bumped", count: state.count }];
        }
        state.count = 0;
        return [{ type: "wasReset" }];
    },
    observe: (state: CounterState) => state,
    legalActions: (): CounterAction[] => [{ type: "bump" }, { type: "reset" }],
    terminal: () => false,
});

type CounterScene = Scene<CounterState, CounterAction, CounterEvent>;
type AnySceneDefinition = SceneDefinition<CounterState, CounterAction, CounterEvent, SceneAssetSpecs, unknown>;

let fake: FakeNatives = installFakeNatives();
let wanted: string[] = [];
let logs: string[] = [];
let calls: string[] = [];
let dispatched: CounterAction[] = [];
const state: CounterState = { count: 0 };

beforeEach(() => {
    fake.restore();
    fake = installFakeNatives();
    wanted = [];
    logs = [];
    calls = [];
    dispatched = [];
    state.count = 0;
});

/**
 * Defines a scene that records each lifecycle call in calls and builds one sprite on enter.
 *
 * @param id - The scene's id.
 * @param extra - Anything to add or override.
 */
function recordingScene(id: string, extra: Partial<AnySceneDefinition> = {}): CounterScene {
    return defineScene(counter, {
        id,
        assets: { picture: { texture: `${id}/picture` } },
        enter: (ctx) => {
            calls.push(`${id}.enter`);
            createSprite(ctx.world, { size: { x: 1, y: 1 } });
        },
        suspend: () => calls.push(`${id}.suspend`),
        resume: () => calls.push(`${id}.resume`),
        exit: () => calls.push(`${id}.exit`),
        input: () => calls.push(`${id}.input`),
        on: {
            bumped: (ctx, event) => calls.push(`${id}.bumped ${tostring(event.count)}`),
        },
        ...(extra as Partial<SceneDefinition<CounterState, CounterAction, CounterEvent, { picture: { texture: string } }, unknown>>),
    });
}

/**
 * Makes a director over the given scenes, answering with wanted.
 *
 * @param scenes - The scenes.
 * @param instantFirstChange - Builds the first stack with no transition.
 */
function makeDirector(scenes: CounterScene[], instantFirstChange = false): SceneDirector<CounterState, CounterAction, CounterEvent> {
    return new SceneDirector({
        instantFirstChange,
        scenes,
        controller: () => wanted,
        state: () => state,
        dispatch: (action) => {
            dispatched.push(action);
            return true;
        },
        log: (message) => logs.push(message),
    });
}

/**
 * Runs frames of real time through a director.
 *
 * @param director - The director.
 * @param seconds - Real seconds per frame.
 * @param count - How many frames.
 */
function runFrames(director: SceneDirector<CounterState, CounterAction, CounterEvent>, seconds: number, count = 1): void {
    for (let index = 0; index < count; index++) {
        director.frame({ ticks: 0, alpha: 0, delta: seconds });
    }
}

const pointerDown = { type: "pointerDown", id: 0, touch: false, x: 1, y: 1, worldX: 1, worldY: 1 } as const;

describe("scene director stack changes", () => {
    it("pushes a scene over another, suspending the one beneath", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b")]);
        wanted = ["a"];
        director.reconcile();
        wanted = ["a", "b"];
        director.reconcile();
        expect(director.stackIds).toEqual(["a", "b"]);
        expect(calls).toEqual(["a.enter", "a.suspend", "b.enter"]);
        expect(fake.stacks).toEqual([["a"], ["a", "b"]]);
        expect(fake.nodeCount()).toBe(6);
    });

    it("gives input to the top scene only and game events to every scene", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b")]);
        wanted = ["a", "b"];
        director.reconcile();
        calls = [];
        director.input(pointerDown);
        director.gameEvent({ type: "bumped", count: 3 });
        director.gameEvent({ type: "wasReset" });
        expect(calls).toEqual(["b.input", "a.bumped 3", "b.bumped 3"]);
    });

    it("pops back to the scene beneath, which resumes", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b")]);
        wanted = ["a", "b"];
        director.reconcile();
        const nodesWithA = 3;
        calls = [];
        wanted = ["a"];
        director.reconcile();
        expect(director.stackIds).toEqual(["a"]);
        expect(calls).toEqual(["b.exit", "a.resume"]);
        expect(fake.nodeCount()).toBe(nodesWithA);
        expect(fake.scopeCount()).toBe(1);
    });

    it("swaps scenes, leaving node and asset counts where they started", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b")]);
        wanted = ["a"];
        director.reconcile();
        const nodes = fake.nodeCount();
        const scopes = fake.scopeCount();
        const references = fake.assetReferences();
        wanted = ["b"];
        director.reconcile();
        expect(calls).toEqual(["a.enter", "a.exit", "b.enter"]);
        wanted = ["a"];
        director.reconcile();
        expect(director.stackIds).toEqual(["a"]);
        expect(fake.nodeCount()).toBe(nodes);
        expect(fake.scopeCount()).toBe(scopes);
        expect(fake.assetReferences()).toBe(references);
        wanted = [];
        director.reconcile();
        expect(fake.nodeCount()).toBe(0);
        expect(fake.scopeCount()).toBe(0);
    });

    it("changes only above the longest shared bottom", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b"), recordingScene("c")]);
        wanted = ["a", "b"];
        director.reconcile();
        calls = [];
        wanted = ["a", "c"];
        director.reconcile();
        expect(calls).toEqual(["b.exit", "c.enter"]);
        expect(director.stackIds).toEqual(["a", "c"]);
    });

    it("leaves the stack alone when the controller names an unknown scene, logging it once", () => {
        const director = makeDirector([recordingScene("a")]);
        wanted = ["a"];
        director.reconcile();
        wanted = ["a", "missing"];
        director.reconcile();
        runFrames(director, 0.1, 3);
        expect(director.stackIds).toEqual(["a"]);
        expect(logs).toHaveLength(1);
        expect(logs[0] ?? "").toBe("scene controller: no scene \"missing\" in [a, missing]; the stack is left as it is");
    });

    it("works out a change a hook's dispatch caused after the hook returns", () => {
        const director = new SceneDirector<CounterState, CounterAction, CounterEvent>({
            scenes: [
                recordingScene("a", {
                    input: (ctx) => {
                        ctx.dispatch({ type: "bump" });
                        calls.push("a.input done");
                    },
                }),
                recordingScene("b"),
            ],
            controller: () => wanted,
            state: () => state,
            dispatch: (action) => {
                dispatched.push(action);
                wanted = ["b"];
                director.reconcile();
                return true;
            },
        });
        wanted = ["a"];
        director.reconcile();
        director.input(pointerDown);
        expect(calls).toEqual(["a.enter", "a.input done", "a.exit", "b.enter"]);
        expect(dispatched).toEqual([{ type: "bump" }]);
    });
});

describe("scene director contexts", () => {
    it("makes a scene naming a context the controls lack a compile error", () => {
        const controls = defineControls({ contexts: { play: ["go"] }, presets: {} });
        const known = defineScene(counter, { id: "known", contexts: ["play", "ui"] });
        const unknownContext = defineScene(counter, { id: "unknown", contexts: ["plya"] });
        const base = { id: "test", title: "", designSize: { width: 1, height: 1 }, game: counter, controls };
        // only type-checked: starting a game needs the engine
        const start = (): void => {
            startGame({ ...base, scenes: [known] });
            // @ts-expect-error -- the controls have no "plya" context
            startGame({ ...base, scenes: [unknownContext] });
        };
        expect(start).toBeTruthy();
        expect(known.contexts).toEqual(["play", "ui"]);
    });

    it("activates the top scene's contexts, and lower ones only where they stay active", () => {
        const director = makeDirector([
            recordingScene("play", { contexts: ["move", "pausing"] }),
            recordingScene("hud", { contexts: ["camera"], contextsStayActive: true }),
            recordingScene("menu", { contexts: ["ui", "pausing"] }),
        ]);
        wanted = ["play"];
        director.reconcile();
        wanted = ["play", "hud", "menu"];
        director.reconcile();
        wanted = ["play"];
        director.reconcile();
        expect(fake.contexts).toEqual([["move", "pausing"], ["camera", "pausing", "ui"], ["move", "pausing"]]);
    });

    it("activates none for a scene that names none, and says nothing while the set is the same", () => {
        const director = makeDirector([
            recordingScene("a", { contexts: ["play"] }),
            recordingScene("b", { contexts: ["play"] }),
            recordingScene("c"),
        ]);
        wanted = ["a"];
        director.reconcile();
        wanted = ["b"];
        director.reconcile();
        expect(fake.contexts).toEqual([["play"]]);
        wanted = ["c"];
        director.reconcile();
        expect(fake.contexts).toEqual([["play"], []]);
    });

    it("switches contexts when the stack changes behind a fade, not when the fade starts", () => {
        const director = makeDirector([
            recordingScene("a", { contexts: ["play"] }),
            recordingScene("b", { contexts: ["ui"], transition: { kind: "fade", duration: 1 } }),
        ]);
        wanted = ["a"];
        director.reconcile();
        wanted = ["b"];
        director.reconcile();
        runFrames(director, 0.25);
        expect(fake.contexts).toEqual([["play"]]);
        runFrames(director, 0.25);
        expect(fake.contexts).toEqual([["play"], ["ui"]]);
        director.shutdown();
        expect(fake.contexts).toEqual([["play"], ["ui"], []]);
    });
});

describe("scene director loading", () => {
    it("keeps the old scene until the new one's assets load, showing a bar after half a second", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b")]);
        wanted = ["a"];
        director.reconcile();
        const nodes = fake.nodeCount();
        fake.setAssetState("b/picture", "loading");
        wanted = ["b"];
        director.reconcile();
        expect(director.stackIds).toEqual(["a"]);
        expect(director.pending).toBe(true);
        runFrames(director, 0.2, 2);
        expect(fake.nodeCount()).toBe(nodes);
        runFrames(director, 0.2);
        expect(fake.nodeCount()).toBe(nodes + 3);
        fake.setAssetState("b/picture", "ready");
        runFrames(director, 0.2);
        expect(director.stackIds).toEqual(["b"]);
        expect(director.pending).toBe(false);
        expect(fake.nodeCount()).toBe(nodes);
    });

    it("lays the loading bar out again when the window is resized", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b")]);
        wanted = ["a"];
        director.reconcile();
        const nodes = fake.nodeCount();
        fake.setAssetState("b/picture", "loading");
        wanted = ["b"];
        runFrames(director, 0.6, 2);
        const barY = (): number | undefined => fake.node(fake.rootChildren("screen")[1] ?? 0)?.position[1];
        expect(barY()).toBe(720 - 48);
        fake.metrics.pixelHeight = 1000;
        director.input({ type: "resize", ...viewMetrics() });
        runFrames(director, 0.1);
        expect(barY()).toBe(1000 - 48);
        expect(fake.nodeCount()).toBe(nodes + 3);
    });

    it("enters anyway when an asset fails, logging it", () => {
        const director = makeDirector([recordingScene("a")]);
        fake.setAssetState("a/picture", "failed");
        wanted = ["a"];
        director.reconcile();
        expect(director.stackIds).toEqual(["a"]);
        expect(logs).toEqual(["scene a: 1 asset(s) failed to load; entering without them"]);
    });

    it("follows the latest answer through rapid changes, never entering what was dropped", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b"), recordingScene("c"), recordingScene("d")]);
        wanted = ["a"];
        director.reconcile();
        fake.defaultAssetState = "loading";
        wanted = ["b"];
        director.reconcile();
        runFrames(director, 0.1);
        wanted = ["c"];
        runFrames(director, 0.1);
        wanted = ["a", "d"];
        runFrames(director, 0.1);
        expect(fake.scopeCount()).toBe(2);
        wanted = ["c"];
        runFrames(director, 0.1);
        expect(director.stackIds).toEqual(["a"]);
        expect(fake.scopeCount()).toBe(2);
        fake.defaultAssetState = "ready";
        runFrames(director, 0.1);
        expect(director.stackIds).toEqual(["c"]);
        expect(calls).toEqual(["a.enter", "a.exit", "c.enter"]);
        expect(fake.scopeCount()).toBe(1);
        expect(fake.stacks).toEqual([["a"], ["c"]]);
    });

    it("preloads the scenes a live scene names and releases them when no longer wanted", () => {
        const director = makeDirector([recordingScene("a", { preload: ["b"] }), recordingScene("b"), recordingScene("c")]);
        wanted = ["a"];
        director.reconcile();
        expect(fake.scopeCount()).toBe(2);
        wanted = ["b"];
        director.reconcile();
        expect(director.stackIds).toEqual(["b"]);
        expect(fake.scopeCount()).toBe(1);
        wanted = ["a"];
        director.reconcile();
        wanted = ["c"];
        director.reconcile();
        expect(fake.scopeCount()).toBe(1);
    });
});

describe("scene director lifecycle", () => {
    it("keeps a keep-alive scene hidden off the stack and brings it back through resume", () => {
        const director = makeDirector([recordingScene("a", { keepAlive: true }), recordingScene("b")]);
        wanted = ["a"];
        director.reconcile();
        const aRoot = fake.rootChildren("world")[0] ?? 0;
        wanted = ["b"];
        director.reconcile();
        expect(director.keptIds).toEqual(["a"]);
        expect(fake.node(aRoot)?.visible).toBe(false);
        expect(fake.scopeCount()).toBe(2);
        wanted = ["a"];
        director.reconcile();
        expect(calls).toEqual(["a.enter", "a.suspend", "b.enter", "b.exit", "a.resume"]);
        expect(fake.node(aRoot)?.visible).toBe(true);
        expect(director.keptIds).toEqual([]);
    });

    it("restores view memory when a scene returns, as a copy", () => {
        const seen: number[] = [];
        const remembering = defineScene(counter, {
            id: "list",
            viewMemory: () => ({ scroll: 0 }),
            enter: (ctx) => {
                seen.push(ctx.memory.scroll);
                ctx.memory.scroll += 5;
            },
        });
        const director = makeDirector([remembering, recordingScene("b")]);
        wanted = ["list"];
        director.reconcile();
        wanted = ["b"];
        director.reconcile();
        wanted = ["list"];
        director.reconcile();
        expect(seen).toEqual([0, 5]);
        expect(director.viewMemories()).toEqual({ list: { scroll: 10 } });
    });

    it("drops view memory that is not plain data, logging it", () => {
        const director = makeDirector([
            defineScene(counter, {
                id: "bad",
                viewMemory: () => ({ node: undefined as ViewNode | undefined }),
                enter: (ctx) => {
                    ctx.memory.node = new ViewNode(ctx.world.handle);
                },
            }),
        ]);
        wanted = ["bad"];
        director.reconcile();
        wanted = [];
        director.reconcile();
        expect(logs).toHaveLength(1);
        expect((logs[0] ?? "").includes("scene bad: view memory not kept")).toBe(true);
        expect(director.viewMemories()).toEqual({});
    });

    it("removes a scene whose enter throws, logs it, and carries on without retrying", () => {
        let attempts = 0;
        const director = makeDirector([
            recordingScene("a"),
            recordingScene("broken", {
                enter: (ctx) => {
                    attempts++;
                    createSprite(ctx.screen, { size: { x: 1, y: 1 } });
                    error("enter failed on purpose");
                },
            }),
        ]);
        wanted = ["a"];
        director.reconcile();
        const nodes = fake.nodeCount();
        wanted = ["a", "broken"];
        director.reconcile();
        runFrames(director, 0.1, 3);
        expect(director.stackIds).toEqual(["a"]);
        expect(calls).toEqual(["a.enter", "a.suspend", "a.resume"]);
        expect(logs).toEqual(["scene broken: enter failed, so the scene was removed and the stack left below it"]);
        expect(attempts).toBe(1);
        expect(fake.nodeCount()).toBe(nodes);
        expect(fake.scopeCount()).toBe(1);
        wanted = ["a"];
        runFrames(director, 0.1);
        wanted = ["a", "broken"];
        runFrames(director, 0.1);
        expect(attempts).toBe(2);
    });

    it("holds the menu pause reason while an overlay is on the stack", () => {
        const director = makeDirector([recordingScene("game"), recordingScene("pause", { overlay: true })]);
        wanted = ["game"];
        director.reconcile();
        expect(fake.paused.has("menu")).toBe(false);
        wanted = ["game", "pause"];
        director.reconcile();
        expect(fake.paused.has("menu")).toBe(true);
        wanted = ["game"];
        director.reconcile();
        expect(fake.paused.has("menu")).toBe(false);
    });

    it("holds the menu pause reason while the first scenes load onto an empty stack", () => {
        const director = makeDirector([recordingScene("game")]);
        fake.setAssetState("game/picture", "loading");
        wanted = ["game"];
        director.reconcile();
        expect(director.stackIds).toEqual([]);
        expect(fake.paused.has("menu")).toBe(true);
        runFrames(director, 0.2);
        expect(fake.paused.has("menu")).toBe(true);
        fake.setAssetState("game/picture", "ready");
        runFrames(director, 0.2);
        expect(director.stackIds).toEqual(["game"]);
        expect(fake.paused.has("menu")).toBe(false);
    });

    it("exits everything on shutdown, keeping view memories", () => {
        const director = makeDirector([
            recordingScene("a", { keepAlive: true, viewMemory: () => ({ seen: true }) }),
            recordingScene("b", { preload: ["c"] }),
            recordingScene("c"),
        ]);
        wanted = ["a"];
        director.reconcile();
        wanted = ["b"];
        director.reconcile();
        director.shutdown();
        expect(director.stackIds).toEqual([]);
        expect(fake.nodeCount()).toBe(0);
        expect(fake.scopeCount()).toBe(0);
        expect(director.viewMemories()).toEqual({ a: { seen: true } });
    });
});

describe("scene transitions", () => {
    it("covers the whole window in dp, and still does when it is resized mid-fade", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b", { transition: { kind: "fade", duration: 1 } })]);
        wanted = ["a"];
        director.reconcile();
        fake.metrics.displayScale = 2;
        wanted = ["b"];
        director.reconcile();
        const cover = fake.rootChildren("screen")[1] ?? 0;
        expect(fake.node(cover)?.size).toEqual([640, 360]);
        fake.metrics.pixelWidth = 2000;
        director.input({ type: "resize", ...viewMetrics() });
        expect(fake.node(cover)?.size).toEqual([1000, 360]);
    });

    it("fades through a colour, swapping behind the cover with a full collection, input blocked", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b", { transition: { kind: "fade", duration: 1 } })]);
        wanted = ["a"];
        director.reconcile();
        const nodes = fake.nodeCount();
        wanted = ["b"];
        director.reconcile();
        expect(director.transitioning).toBe(true);
        const cover = fake.rootChildren("screen")[1] ?? 0;
        runFrames(director, 0.25);
        expect(fake.node(cover)?.opacity).toBe(0.5);
        director.input(pointerDown);
        expect(director.stackIds).toEqual(["a"]);
        runFrames(director, 0.25);
        expect(director.stackIds).toEqual(["b"]);
        expect(fake.collections).toBe(1);
        expect(fake.node(cover)?.opacity).toBe(1);
        runFrames(director, 0.25);
        expect(fake.node(cover)?.opacity).toBe(0.5);
        runFrames(director, 0.25);
        expect(director.transitioning).toBe(false);
        expect(fake.nodeCount()).toBe(nodes);
        expect(calls).toEqual(["a.enter", "a.exit", "b.enter"]);
        director.input(pointerDown);
        expect(calls[calls.length - 1]).toBe("b.input");
    });

    it("builds the first stack at once when asked, as after a hot reload, then transitions as usual", () => {
        const fading = { transition: { kind: "fade", duration: 1 } } as const;
        const director = makeDirector([recordingScene("a", fading), recordingScene("b", fading)], true);
        wanted = ["a"];
        director.reconcile();
        expect(director.transitioning).toBe(false);
        expect(director.stackIds).toEqual(["a"]);
        wanted = ["b"];
        director.reconcile();
        expect(director.transitioning).toBe(true);
    });

    it("crossfades, with both scenes live until the old one has faded out", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b", { transition: { kind: "crossfade", duration: 1 } })]);
        wanted = ["a"];
        director.reconcile();
        const aRoot = fake.rootChildren("world")[0] ?? 0;
        wanted = ["b"];
        director.reconcile();
        const bRoot = fake.rootChildren("world")[1] ?? 0;
        expect(director.stackIds).toEqual(["b"]);
        runFrames(director, 0.25);
        expect(fake.node(aRoot)?.opacity).toBe(0.75);
        expect(fake.node(bRoot)?.opacity).toBe(0.25);
        expect(calls).toEqual(["a.enter", "b.enter"]);
        runFrames(director, 0.75);
        expect(calls).toEqual(["a.enter", "b.enter", "a.exit"]);
        expect(fake.node(aRoot)).toBe(undefined);
        expect(fake.node(bRoot)?.opacity).toBe(1);
        expect(director.transitioning).toBe(false);
    });

    it("pops through the leaving scene's transition, then works towards the latest answer", () => {
        const director = makeDirector([recordingScene("a"), recordingScene("b", { transition: { kind: "fade", duration: 0.5 } }), recordingScene("c")]);
        wanted = ["a", "b"];
        director.reconcile();
        runFrames(director, 0.5, 2);
        calls = [];
        wanted = ["a"];
        runFrames(director, 0.1);
        expect(director.transitioning).toBe(true);
        wanted = ["c"];
        runFrames(director, 0.25, 3);
        expect(director.stackIds).toEqual(["c"]);
        expect(calls).toEqual(["b.exit", "a.resume", "a.exit", "c.enter"]);
    });
});

describe("scene tasks", () => {
    it("waits on seconds, tweens and conditions, pausing while suspended and stopping on exit", () => {
        const steps: string[] = [];
        let ready = false;
        let timer = 0;
        const animated = defineScene(counter, {
            id: "animated",
            enter: (ctx) => {
                ctx.run(
                    (function* () {
                        steps.push("start");
                        yield 0.5;
                        steps.push("after seconds");
                        const tween = ctx.world.tween({ opacity: 0 }, { duration: 1 });
                        timer = tween.handle;
                        yield tween;
                        steps.push("after tween");
                        yield () => ready;
                        steps.push("after condition");
                        yield 10;
                        steps.push("never");
                    })(),
                );
            },
        });
        const director = makeDirector([animated, recordingScene("over")]);
        wanted = ["animated"];
        director.reconcile();
        expect(steps).toEqual(["start"]);
        wanted = ["animated", "over"];
        director.reconcile();
        runFrames(director, 1, 3);
        expect(steps).toEqual(["start"]);
        wanted = ["animated"];
        runFrames(director, 0.1);
        runFrames(director, 0.3);
        expect(steps).toEqual(["start"]);
        runFrames(director, 0.3);
        expect(steps).toEqual(["start", "after seconds"]);
        runFrames(director, 0.1);
        fake.finishTween(timer);
        runFrames(director, 0.1);
        expect(steps).toEqual(["start", "after seconds", "after tween"]);
        ready = true;
        runFrames(director, 0.1);
        expect(steps).toEqual(["start", "after seconds", "after tween", "after condition"]);
        wanted = [];
        director.reconcile();
        runFrames(director, 20, 2);
        expect(steps).toEqual(["start", "after seconds", "after tween", "after condition"]);
    });

    it("ends a task that throws, leaving the scene's other tasks running", () => {
        let counted = 0;
        const director = makeDirector([
            defineScene(counter, {
                id: "tasks",
                enter: (ctx) => {
                    ctx.run(
                        (function* () {
                            yield 0.1;
                            error("task failed on purpose");
                        })(),
                    );
                    ctx.run(
                        (function* () {
                            for (;;) {
                                counted++;
                                yield 0.1;
                            }
                        })(),
                    );
                },
                update: (ctx) => {
                    calls.push(`tasks ${tostring(ctx.taskCount)}`);
                },
            }),
        ]);
        wanted = ["tasks"];
        director.reconcile();
        runFrames(director, 0.1, 3);
        expect(counted).toBe(4);
        expect(calls).toEqual(["tasks 2", "tasks 1", "tasks 1"]);
    });
});

describe("prefabs", () => {
    it("build typed view inside a scene and die with it", () => {
        const badge = definePrefab((ctx, parent, props: { size: number }) => {
            const node = createSprite(parent, { size: { x: props.size, y: props.size } });
            return { node, grow: () => node.tween({ scale: { x: 2, y: 2 } }, { duration: 0.1 }) };
        });
        const director = makeDirector([
            defineScene(counter, {
                id: "badges",
                enter: (ctx) => {
                    badge(ctx, ctx.screen, { size: 8 }).grow();
                    badge(ctx, ctx.screen, { size: 16 });
                },
            }),
        ]);
        wanted = ["badges"];
        director.reconcile();
        expect(fake.nodeCount()).toBe(4);
        wanted = [];
        director.reconcile();
        expect(fake.nodeCount()).toBe(0);
    });
});
