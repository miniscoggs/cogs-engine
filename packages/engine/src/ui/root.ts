// The reconciler: keeps a tree of instances, and the view nodes of its host elements, in step with
// the elements a mounted UI describes. A flush renders what is dirty, then commits: dropped
// elements are cleaned up and their nodes destroyed, nodes put in order, and effects run.

import { createNode } from "../view";
import type { ViewNode, ViewParent } from "../view";
import { shallowEqual } from "./equal";
import { abandonRender, cleanUpEffects, endHooks, hasPendingEffects, isRendering, renderWithHooks, runEffects } from "./hooks";
import type { UiRef } from "./hooks";
import { applyHostProps } from "./host";
import type { UiInstance, UiScheduler } from "./instance";
import { flattenChildren } from "./jsx";
import type { UiChild, UiElement, UiElementProps, UiKey, UiNode } from "./jsx";

/** A mounted UI, as {@link mountUi} returns it. */
interface UiRoot {
    /** False once unmounted, by hand or because the node it was mounted under is gone. */
    readonly mounted: boolean;
    /**
     * Shows another element, keeping the state of the components both have. Mounts it afresh after
     * a component threw, which takes the whole root down.
     *
     * @param element - What to show.
     */
    update(element: UiNode): void;
    /** Undoes its effects and destroys its nodes; calling it again does nothing. */
    unmount(): void;
}

/** Renders one flush may take to settle, before state that changes on every render is an error. */
const MAX_RENDERS = 25;

/** The roots with something to render at the next flush. */
let dirtyRoots: UiRootTree[] = [];

/** One mounted tree and the work waiting on it. */
class UiRootTree implements UiRoot, UiScheduler {
    private readonly parent: ViewParent;
    private readonly label: string;
    private element: UiNode;
    /** Holds the root's nodes; undefined until mounted and after a failure. */
    private container: UiInstance | undefined;
    private sequence = 0;
    private elementChanged = false;
    private queued = false;
    private working = false;
    private closed = false;
    private dirty: UiInstance[] = [];
    // what the renders so far leave for the commit
    private removed: UiInstance[] = [];
    private reordered = new Set<UiInstance>();
    private withEffects: UiInstance[] = [];

    /**
     * Makes a root with nothing in it.
     *
     * @param parent - Where its nodes go.
     * @param label - Names it in logged errors.
     */
    constructor(parent: ViewParent, label: string) {
        this.parent = parent;
        this.label = label;
    }

    get mounted(): boolean {
        return !this.closed;
    }

    update(element: UiNode): void {
        if (this.closed) {
            throw new Error(`${this.label}: update was called after unmount`);
        }
        if (isRendering()) {
            throw new Error(`${this.label}: a UI was mounted or updated during a render; do it in an effect`);
        }
        this.element = element;
        this.elementChanged = true;
        this.flush();
    }

    unmount(): void {
        this.closed = true;
        if (!this.working) {
            this.tearDown(); // otherwise the flush under way does it
        }
    }

    schedule(instance: UiInstance): void {
        if (!instance.mounted) {
            return;
        }
        instance.dirty = true;
        this.dirty.push(instance);
        if (!this.queued) {
            this.queued = true;
            dirtyRoots.push(this);
        }
    }

    /** Brings the tree up to date, protected; a throw takes the root down and leaves others alone. */
    flush(): void {
        this.queued = false;
        if (this.working || this.closed) {
            return;
        }
        if (this.container?.node?.destroyed === true) {
            this.unmount();
            return;
        }
        this.working = true;
        const settled = cogs_native.guard(this.label, () => {
            this.settle();
        });
        this.working = false;
        if (!settled) {
            abandonRender();
        }
        if (!settled || this.closed) {
            this.tearDown();
        }
    }

    /** Renders and commits until nothing is left to do, as effects may change state. */
    private settle(): void {
        let renders = 0;
        while (!this.closed) {
            if (this.elementChanged || this.dirty.length > 0) {
                renders++;
                if (renders > MAX_RENDERS) {
                    throw new Error("ui: state changes on every render; give the effect dependencies, or set state in a handler");
                }
                this.render();
            } else if (this.removed.length > 0 || this.reordered.size > 0 || this.withEffects.length > 0) {
                this.commit();
            } else {
                return;
            }
        }
    }

    /** Renders the root's element if it changed, then each dirty component, parents first. */
    private render(): void {
        if (this.elementChanged) {
            this.elementChanged = false;
            this.container ??= this.createContainer();
            this.reconcileChildren(this.container, flattenChildren(this.element));
        }
        const dirty = this.dirty;
        this.dirty = [];
        dirty.sort((left, right) => (left.depth === right.depth ? left.sequence - right.sequence : left.depth - right.depth));
        for (const instance of dirty) {
            // its parent's render may have rendered or dropped it already
            if (instance.mounted && instance.dirty) {
                this.renderComponent(instance);
            }
        }
    }

    /** Applies what the renders left: removals, node order, then effects. */
    private commit(): void {
        const { removed, reordered, withEffects } = this;
        this.removed = [];
        this.reordered = new Set();
        this.withEffects = [];
        for (const instance of removed) {
            this.dispose(instance, false);
        }
        for (const host of reordered) {
            if (host.mounted) {
                placeNodes(host);
            }
        }
        const live = withEffects.filter((instance) => instance.mounted);
        for (const instance of live) {
            cleanUpEffects(instance, this.label, true);
        }
        for (const instance of live) {
            runEffects(instance);
        }
    }

    /** Removes everything the root made. */
    private tearDown(): void {
        const removed = [...this.removed, ...(this.container?.children ?? [])];
        const node = this.container?.node;
        this.container = undefined;
        this.elementChanged = false;
        this.dirty = [];
        this.removed = [];
        this.reordered = new Set();
        this.withEffects = [];
        removed.forEach((instance) => detach(instance));
        for (const instance of removed) {
            this.dispose(instance, false);
        }
        if (node !== undefined && !node.destroyed) {
            node.destroy();
        }
    }

    /** Makes the instance over the root's own node, which has no layout, so its children are placed against the window. */
    private createContainer(): UiInstance {
        const container = this.createInstance({ type: "box", key: undefined, props: { children: [] } }, undefined);
        container.node = createNode(this.parent);
        return container;
    }

    /**
     * Makes an instance with nothing in it yet.
     *
     * @param element - Its element.
     * @param parent - The instance above.
     */
    private createInstance(element: UiElement, parent: UiInstance | undefined): UiInstance {
        this.sequence++;
        return {
            root: this,
            parent,
            host: parent?.node === undefined ? parent?.host : parent,
            depth: parent === undefined ? 0 : parent.depth + 1,
            sequence: this.sequence,
            element,
            children: [],
            mounted: true,
            placed: [],
            dirty: false,
            rendered: false,
            hooks: [],
        };
    }

    /**
     * Matches an instance's children to new elements: a keyed one to the child with its key, any
     * other to the next unkeyed child of its type. The rest mount or unmount.
     *
     * @param parent - The instance.
     * @param elements - Its children now.
     */
    private reconcileChildren(parent: UiInstance, elements: UiChild[]): void {
        const before = parent.children;
        const keyed = new Map<UiKey, UiInstance>();
        const unkeyed = new Map<UiElement["type"], UiInstance[]>(); // last first, to pop in order
        for (let index = before.length - 1; index >= 0; index--) {
            const child = before[index];
            if (child === undefined) {
                continue;
            }
            const { key, type } = child.element;
            if (key !== undefined) {
                keyed.set(key, child);
                continue;
            }
            const sameType = unkeyed.get(type);
            if (sameType === undefined) {
                unkeyed.set(type, [child]);
            } else {
                sameType.push(child);
            }
        }
        const after: UiInstance[] = [];
        const kept = new Set<UiInstance>();
        const keys = new Set<UiKey>();
        for (const element of elements) {
            if (typeof element !== "object") {
                throw new Error(`ui: "${element}" must be inside a <text>`);
            }
            const { key, type } = element;
            if (key !== undefined) {
                if (keys.has(key)) {
                    throw new Error(`ui: two children of one element have the key "${key}"`);
                }
                keys.add(key);
            }
            const match = key === undefined ? unkeyed.get(type)?.pop() : keyed.get(key);
            if (match !== undefined && match.element.type === type) {
                kept.add(match);
                after.push(match);
                this.updateInstance(match, element);
            } else {
                after.push(this.mountInstance(element, parent));
            }
        }
        for (const child of before) {
            if (!kept.has(child)) {
                detach(child);
                this.removed.push(child);
            }
        }
        parent.children = after;
        const host = parent.node === undefined ? parent.host : parent;
        if (host !== undefined && (before.length !== after.length || after.some((child, index) => before[index] !== child))) {
            this.reordered.add(host);
        }
    }

    /**
     * Mounts an element with everything under it.
     *
     * @param element - The element.
     * @param parent - The instance above.
     */
    private mountInstance(element: UiElement, parent: UiInstance): UiInstance {
        const instance = this.createInstance(element, parent);
        const host = instance.host;
        if (typeof element.type !== "string") {
            this.renderComponent(instance);
        } else if (host?.node !== undefined) {
            const node = createNode(host.node);
            host.placed.push(node);
            instance.node = node;
            applyHostProps(element.type, node, undefined, element.props);
            moveRef(node, undefined, element.props);
            this.reconcileHostChildren(instance);
        }
        return instance;
    }

    /**
     * Gives an instance its element from a new render. A component whose props are the same, one
     * by one, does not render again.
     *
     * @param instance - The instance.
     * @param element - An element of the same type.
     */
    private updateInstance(instance: UiInstance, element: UiElement): void {
        const before = instance.element;
        if (before === element && !instance.dirty) {
            return;
        }
        instance.element = element;
        if (typeof element.type !== "string") {
            if (instance.consumers !== undefined && before.props.value !== element.props.value) {
                instance.consumers.forEach((consumer) => this.schedule(consumer));
            }
            if (instance.dirty || !sameProps(before.props, element.props)) {
                this.renderComponent(instance);
            }
        } else if (instance.node !== undefined) {
            applyHostProps(element.type, instance.node, before.props, element.props);
            moveRef(instance.node, before.props, element.props);
            this.reconcileHostChildren(instance);
        }
    }

    /**
     * Reconciles what is inside a host element; a text's children are its words.
     *
     * @param instance - The host element's instance.
     */
    private reconcileHostChildren(instance: UiInstance): void {
        if (instance.element.type === "box") {
            this.reconcileChildren(instance, instance.element.props.children);
        }
    }

    /**
     * Calls a component and reconciles what it returns.
     *
     * @param instance - The component's instance.
     */
    private renderComponent(instance: UiInstance): void {
        instance.dirty = false; // first, as the render may set state
        const children = flattenChildren(renderWithHooks(instance));
        this.reconcileChildren(instance, children);
        if (hasPendingEffects(instance)) {
            this.withEffects.push(instance); // after its children's
        }
    }

    /**
     * Ends an unmounted instance: its effects, then its children, then its node.
     *
     * @param instance - The instance.
     * @param covered - Whether a node above it is about to go, which takes its nodes along.
     */
    private dispose(instance: UiInstance, covered: boolean): void {
        endHooks(instance, this.label);
        const node = instance.node;
        for (const child of instance.children) {
            this.dispose(child, covered || node !== undefined);
        }
        if (node === undefined) {
            return;
        }
        moveRef(node, instance.element.props, undefined);
        if (!covered && !node.destroyed) {
            node.destroy();
        }
    }
}

/**
 * Marks a dropped instance and everything under it, so none of it renders again.
 *
 * @param instance - The instance.
 */
function detach(instance: UiInstance): void {
    instance.mounted = false;
    instance.children.forEach((child) => detach(child));
}

/**
 * Returns whether two renders gave a component the same props. JSX makes a new list of children
 * every time, so those are compared one by one.
 *
 * @param before - The last render's props.
 * @param after - This render's.
 */
function sameProps(before: UiElementProps, after: UiElementProps): boolean {
    if (!shallowEqual(before.children, after.children)) {
        return false;
    }
    return shallowEqual({ ...before, children: after.children }, after);
}

/**
 * Points an element's ref at its node, and empties the ref it had before.
 *
 * @param node - The element's node.
 * @param before - The last render's props, if any.
 * @param after - This render's, or undefined when it unmounts.
 */
function moveRef(node: ViewNode, before: UiElementProps | undefined, after: UiElementProps | undefined): void {
    const last = before?.ref as UiRef<ViewNode | undefined> | undefined;
    const next = after?.ref as UiRef<ViewNode | undefined> | undefined;
    if (last === next) {
        return;
    }
    if (last?.current === node) {
        last.current = undefined;
    }
    if (next !== undefined) {
        next.current = node;
    }
}

/**
 * Appends the topmost nodes of some instances to a list, in order.
 *
 * @param instances - The instances.
 * @param nodes - The list.
 */
function collectNodes(instances: UiInstance[], nodes: ViewNode[]): void {
    for (const instance of instances) {
        if (instance.node === undefined) {
            collectNodes(instance.children, nodes);
        } else {
            nodes.push(instance.node);
        }
    }
}

/**
 * Puts the nodes under a host element in the order of its children. The engine can only move a node
 * to the end, so the longest run that is in order stays and the rest follow it.
 *
 * @param host - The host element's instance.
 */
function placeNodes(host: UiInstance): void {
    const parent = host.node;
    if (parent === undefined) {
        return;
    }
    const wanted: ViewNode[] = [];
    collectNodes(host.children, wanted);
    let settled = 0;
    for (const node of host.placed) {
        if (node === wanted[settled]) {
            settled++;
        }
    }
    for (const node of wanted.slice(settled)) {
        node.setParent(parent);
    }
    host.placed = wanted;
}

/**
 * Shows an element under a node and keeps it up to date as its components' state changes. The
 * outermost elements are placed against the window by their `anchor`. Needs the app built with the
 * `ui` module. A scene uses its context's `mount`, which unmounts with it.
 *
 * @param parent - A node, or "screen" for the top of the tree.
 * @param element - What to show.
 * @param label - Names it in logged errors.
 * @returns The mounted UI, to update or unmount.
 *
 * @example
 * ```tsx
 * import { h, mountUi } from "@cogs/engine/ui";
 *
 * const hud = mountUi("screen", <Hud lives={3} />);
 * hud.update(<Hud lives={2} />);
 * hud.unmount();
 * ```
 */
function mountUi(parent: ViewParent, element: UiNode, label = "ui"): UiRoot {
    const root = new UiRootTree(parent, label);
    root.update(element);
    return root;
}

/** Renders every root whose state changed; the app calls this once a frame and after each dispatch. */
function flushUi(): void {
    if (dirtyRoots.length === 0 || isRendering()) {
        return;
    }
    const roots = dirtyRoots;
    dirtyRoots = [];
    for (const root of roots) {
        root.flush();
    }
}

export { flushUi, mountUi };
export type { UiRoot };
