// Where the focus goes when a scope opens: back to where it was in it, else to the element that
// asks for it, else to the first that can take it.

import type { UiInstance } from "./instance";
import { containersUnder, findElement } from "./root";

/**
 * An element's place in its scope, as plain data: for each step down, the child's key or its index.
 * It finds the same element once the scene is built again.
 */
type UiFocusPath = string[];

/**
 * Returns the step from an instance to one of its children.
 *
 * @param child - The child.
 * @param index - Its index.
 */
function pathStep(child: UiInstance, index: number): string {
    const key = child.element.key;
    return key === undefined ? tostring(index) : `key ${tostring(key)}`;
}

/**
 * Appends the elements that can take the focus to a list, in order, those with autoFocus apart.
 *
 * @param instances - Where to look.
 * @param wanting - Those with autoFocus.
 * @param others - The rest.
 */
function collectFocusable(instances: UiInstance[], wanting: UiInstance[], others: UiInstance[]): void {
    for (const instance of instances) {
        if (instance.node !== undefined && instance.element.props.focusable === true) {
            (instance.element.props.autoFocus === true ? wanting : others).push(instance);
        }
        collectFocusable(instance.children, wanting, others);
    }
}

/**
 * Tries to focus an element.
 *
 * @param element - The element, if there is one.
 * @returns Whether it took the focus.
 */
function focusElement(element: UiInstance | undefined): boolean {
    return element?.node !== undefined && cogs_native.ui_focus(element.node.handle);
}

/** Follows the top scope and keeps where the focus was in each; the scene director has one. */
class UiFocusKeeper {
    private scope: number = 0;
    /** The last focused node of each scope, by handle. */
    private readonly last = new Map<number, number>();

    /**
     * Notes where the focus is. Called whenever it may be about to move to another scope.
     */
    remember(): void {
        const focused = cogs_native.ui_focused();
        if (focused !== 0) {
            this.last.set(cogs_native.ui_scope(), focused);
        }
    }

    /**
     * Focuses an element if another scope is on top than at the last call.
     *
     * @param wanted - Whether to; false when the player uses a pointer or no menu is open.
     * @param savedPath - Returns where the focus was in a scope built again since.
     */
    follow(wanted: boolean, savedPath: (this: void, scope: number) => UiFocusPath | undefined): void {
        const scope = cogs_native.ui_scope();
        if (scope !== this.scope) {
            this.scope = scope;
            for (const known of [...this.last.keys()]) {
                if (!cogs_native.node_alive(known as cogs_native.NodeHandle)) {
                    this.last.delete(known);
                }
            }
            if (wanted && scope !== 0) {
                this.enter(scope, savedPath(scope));
            }
        }
        this.remember();
    }

    /**
     * Focuses an element of the top scope as when it came on top, eg at the first direction pressed
     * after a pointer opened it.
     *
     * @param savedPath - Returns where the focus was in a scope built again since.
     * @returns Whether one took the focus.
     */
    enterTop(savedPath: (this: void, scope: number) => UiFocusPath | undefined): boolean {
        const scope = cogs_native.ui_scope();
        return scope !== 0 && this.enter(scope, savedPath(scope));
    }

    /**
     * Returns where the focus last was in a scene's scope, or undefined when it was nowhere in it.
     *
     * @param scope - The scene's screen node.
     */
    path(scope: number): UiFocusPath | undefined {
        let instance = findElement(this.last.get(scope) ?? 0);
        if (instance === undefined) {
            return undefined;
        }
        const steps: UiFocusPath = [];
        while (instance.parent !== undefined) {
            steps.push(pathStep(instance, instance.parent.children.indexOf(instance)));
            instance = instance.parent;
        }
        const container = containersUnder(scope).indexOf(instance);
        return container < 0 ? undefined : [...steps, tostring(container)].reverse();
    }

    /**
     * Focuses an element of a scope that has just come on top.
     *
     * @param scope - The scope's node.
     * @param savedPath - Where the focus was in it before it was built again.
     * @returns Whether one took the focus.
     */
    private enter(scope: number, savedPath: UiFocusPath | undefined): boolean {
        const element = findElement(scope);
        const tops = element === undefined ? containersUnder(scope) : [element];
        if (focusElement(findElement(this.last.get(scope) ?? 0))) {
            return true;
        }
        if (savedPath !== undefined) {
            let found: UiInstance | undefined;
            let level = tops;
            for (const step of savedPath) {
                found = level.find((child, index) => pathStep(child, index) === step);
                level = found?.children ?? [];
            }
            if (focusElement(found)) {
                return true;
            }
        }
        const wanting: UiInstance[] = [];
        const others: UiInstance[] = [];
        collectFocusable(tops, wanting, others);
        return [...wanting, ...others].some((candidate) => focusElement(candidate));
    }
}

export { UiFocusKeeper };
export type { UiFocusPath };
