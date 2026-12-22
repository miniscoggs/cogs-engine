// SceneContext: what a scene's hooks are handed. It owns the scene's two root nodes, its tasks and
// its mounted UI, so everything made through it goes when the scene exits.

import { guarded } from "../errors/guarded";
import { audio } from "../app/services";
import type { GameAction } from "../rules";
import { mountUi } from "../ui";
import type { UiNode, UiRoot } from "../ui";
import { ViewTween } from "../view";
import type { ViewNode } from "../view";
import type { SceneAssetHandles } from "./scene";

/**
 * What a task yields to wait: a number of real seconds, a tween or timer until it is no longer
 * active, or a condition checked once a frame until it is true.
 */
type SceneWait = number | ViewTween | ((this: void) => boolean);

/** A multi-step animation, written as a generator that yields what to wait for between steps. */
type SceneTaskBody = Generator<SceneWait, void, undefined>;

/** A task as ctx.run returns it. */
class SceneTask {
    private readonly body: SceneTaskBody;
    private readonly label: string;
    private waitSeconds = 0;
    private waitTween: ViewTween | undefined;
    private waitCondition: ((this: void) => boolean) | undefined;
    private finished = false;

    /**
     * Wraps a started generator; the context steps it.
     *
     * @param body - The generator.
     * @param label - Names the task's scene in logged errors.
     */
    constructor(body: SceneTaskBody, label: string) {
        this.body = body;
        this.label = label;
    }

    /** Whether it has returned, failed or been cancelled. */
    get done(): boolean {
        return this.finished;
    }

    /** Stops it where it is; it never runs again. */
    cancel(): void {
        this.finished = true;
        this.waitTween = undefined;
        this.waitCondition = undefined;
    }

    /**
     * Runs the task on to its next wait if the current one is over.
     *
     * @param delta - Real seconds since the last step.
     */
    step(delta: number): void {
        if (this.finished) {
            return;
        }
        if (this.waitSeconds > 0) {
            this.waitSeconds -= delta;
            if (this.waitSeconds > 0) {
                return;
            }
        }
        if (this.waitTween !== undefined) {
            if (this.waitTween.active) {
                return;
            }
            this.waitTween = undefined;
        }
        const condition = this.waitCondition;
        if (condition !== undefined) {
            let met = false;
            const checked = guarded(`${this.label} task condition`, () => {
                met = condition();
            });
            if (!checked) {
                this.cancel();
                return;
            }
            if (!met) {
                return;
            }
            this.waitCondition = undefined;
        }
        this.resume();
    }

    /** Resumes the generator to its next yield, protected; a throw ends the task. */
    resume(): void {
        let result: IteratorResult<SceneWait, void> | undefined;
        const body = this.body;
        const resumed = guarded(`${this.label} task`, () => {
            result = body.next();
        });
        if (!resumed || result === undefined || result.done === true) {
            this.cancel();
            return;
        }
        const wait = result.value;
        if (typeof wait === "number") {
            this.waitSeconds = wait;
        } else if (wait instanceof ViewTween) {
            this.waitTween = wait;
        } else {
            this.waitCondition = wait;
        }
    }
}

/** What the director gives a context when it creates one. */
interface SceneContextSetup<State, Action extends GameAction, Assets> {
    id: string;
    assets: SceneAssetHandles<Assets>;
    memory: unknown;
    state: (this: void) => State;
    dispatch: (this: void, action: Action) => boolean;
}

/**
 * A scene's own view and services, handed to each of its hooks. Nodes created under world or
 * screen, and tasks started with run, end with the scene.
 */
class SceneContext<State, Action extends GameAction, Assets, Memory> {
    /** The scene's id. */
    readonly id: string;
    /** The scene's node under the world root; build world-space view under it. */
    readonly world: ViewNode;
    /** The scene's node under the screen root; build screen-space view under it. */
    readonly screen: ViewNode;
    /** The scene's declared assets, loaded into its own scope, by the names it declared. */
    readonly assets: SceneAssetHandles<Assets>;
    /** The engine's audio. */
    readonly audio = audio;
    /** The scene's view memory: change it freely, it is kept as plain data when the scene exits. */
    memory: Memory;
    private readonly dispatcher: (this: void, action: Action) => boolean;
    private readonly stateReader: (this: void) => State;
    private tasks: SceneTask[] = [];
    private uiRoots: UiRoot[] = [];

    /**
     * Creates the context with its two roots; the director calls this.
     *
     * @param setup - The scene's id, assets, memory and dispatch.
     * @param world - Its node under the world root.
     * @param screen - Its node under the screen root.
     */
    constructor(setup: SceneContextSetup<State, Action, Assets>, world: ViewNode, screen: ViewNode) {
        this.id = setup.id;
        this.assets = setup.assets;
        this.memory = setup.memory as Memory;
        this.dispatcher = setup.dispatch;
        this.stateReader = setup.state;
        this.world = world;
        this.screen = screen;
    }

    /** The game's state now, eg for a task between waits; read it, never change it. */
    get state(): State {
        return this.stateReader();
    }

    /**
     * Applies a player action to the game's rules, as the app's dispatch does.
     *
     * @param action - The action.
     * @returns Whether the rules accepted it.
     */
    dispatch(action: Action): boolean {
        return this.dispatcher(action);
    }

    /**
     * Returns an unseeded random number in [0, 1), for cosmetics only: never for anything the
     * rules decide.
     */
    random(): number {
        return math.random();
    }

    /**
     * Shows a UI element under the scene's screen node until the scene exits.
     *
     * @param element - What to show.
     * @returns The mounted UI, to update or unmount it early.
     *
     * @example
     * ```tsx
     * ctx.mount(<Hud font={ctx.assets.font} />);
     * ```
     */
    mount(element: UiNode): UiRoot {
        const root = mountUi(this.screen, element, `scene ${this.id} ui`);
        this.uiRoots = this.uiRoots.filter((other) => other.mounted);
        this.uiRoots.push(root);
        return root;
    }

    /**
     * Starts a task: a generator run at once up to its first yield, then once a frame while the
     * scene is not suspended. It stops when the scene exits.
     *
     * @param body - The started generator; it yields seconds, a tween or a condition to wait on.
     * @returns The task, to cancel it early.
     *
     * @example
     * ```ts
     * ctx.run((function* () {
     *     yield banner.tween({ opacity: 1 }, { duration: 0.3 });
     *     yield 1.5;
     *     yield () => input.held("confirm");
     *     ctx.dispatch({ type: "start" });
     * })());
     * ```
     */
    run(body: SceneTaskBody): SceneTask {
        const task = new SceneTask(body, `scene ${this.id}`);
        this.tasks.push(task);
        task.resume();
        return task;
    }

    /** The number of tasks still running. */
    get taskCount(): number {
        return this.tasks.filter((task) => !task.done).length;
    }

    /**
     * Steps every task once; the director calls this each frame the scene is not suspended.
     *
     * @param delta - Real seconds since the last frame.
     */
    stepTasks(delta: number): void {
        // a task may start others; those wait for the next frame
        const running = this.tasks;
        this.tasks = [];
        for (const task of running) {
            task.step(delta);
        }
        this.tasks = [...running.filter((task) => !task.done), ...this.tasks.filter((task) => !task.done)];
    }

    /** Cancels every task; the director calls this when the scene exits. */
    cancelTasks(): void {
        for (const task of this.tasks) {
            task.cancel();
        }
        this.tasks = [];
    }

    /** Unmounts the scene's UI, then destroys its nodes; the director calls this when the scene exits. */
    destroyView(): void {
        const roots = this.uiRoots;
        this.uiRoots = [];
        roots.forEach((root) => root.unmount());
        this.world.destroy();
        this.screen.destroy();
    }
}

export { SceneContext, SceneTask };
export type { SceneContextSetup, SceneTaskBody, SceneWait };
