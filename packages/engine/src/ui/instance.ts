// The tree a mounted UI keeps between renders: one instance for each element on screen.

import type { ViewNode } from "../view";
import type { UiHook, UiStoreHook } from "./hooks";
import type { UiElement } from "./jsx";

/** What an instance asks of the root it is in. */
interface UiScheduler {
    /** Names the root in logged errors. */
    readonly label: string;
    /** The hooks reading a store in the root's components. */
    readonly readers: Set<UiStoreHook>;
    /** Has the instance's component rendered again at the next flush. */
    schedule(instance: UiInstance): void;
}

/** One mounted element: a component with its hooks, or a host element with its node. */
interface UiInstance {
    readonly root: UiScheduler;
    /** Undefined for a root's container only. */
    readonly parent: UiInstance | undefined;
    /** The nearest instance above with a node, which this one's nodes go under. */
    readonly host: UiInstance | undefined;
    readonly depth: number;
    /** Counts up as instances mount, to order those of equal depth. */
    readonly sequence: number;
    element: UiElement;
    children: UiInstance[];
    /** False from the render that drops it. */
    mounted: boolean;

    /** Host elements only. */
    node?: ViewNode;
    /** The nodes under node in the engine's order; may still list destroyed ones. */
    placed: ViewNode[];

    /** Components only: whether state or a context it reads changed since it rendered. */
    dirty: boolean;
    /** Whether it has rendered, so its hooks are fixed. */
    rendered: boolean;
    hooks: UiHook[];
    /** A context provider's readers. */
    consumers?: Set<UiInstance>;
}

export type { UiInstance, UiScheduler };
