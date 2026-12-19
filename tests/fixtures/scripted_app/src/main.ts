// The scripted app fixture: starts a game in the engine and exports functions the C++ tests call
// to drive it and read what happened.

import { createSprite, createText, assets, clock, startGame, wait } from "@cogs/engine";
import type { AppInputEvent, ViewNode } from "@cogs/engine";

import { counterGame } from "./counter";
import { moveDestroyedNode, useTextureAsNode } from "./misuse";

const eventLines: string[] = [];
let framesSeen = 0;
let throwNextFrame = false;
let box: ViewNode | undefined;

/**
 * Describes an input event as one line.
 *
 * @param event - The event.
 */
function describeEvent(event: AppInputEvent): string {
    switch (event.type) {
        case "actionPressed":
        case "actionReleased":
            return `${event.type} ${event.action}`;
        case "pointerDown":
        case "pointerMove":
        case "pointerUp":
            return `${event.type} ${tostring(event.id)} ${tostring(Math.round(event.x))},${tostring(Math.round(event.y))}`;
        case "resize":
            return `resize ${tostring(event.width)}x${tostring(event.height)}`;
        case "backgrounded":
        case "foregrounded":
            return event.type;
    }
}

const app = startGame({
    title: "Scripted fixture",
    designSize: { width: 64, height: 64 },
    actions: { jump: ["Space", "mouse:right"], bump: ["B"] },
    game: counterGame,
    seed: 7,
    start: () => {
        box = createSprite("screen", { size: { x: 16, y: 16 }, position: { x: 32, y: 32 }, tint: { r: 0, g: 1, b: 0, a: 1 } });
    },
    input: (running, event) => {
        eventLines.push(describeEvent(event));
        if (event.type === "actionPressed" && event.action === "bump") {
            running.dispatch({ type: "bump" });
        }
    },
    gameEvent: (_running, stamped) => {
        eventLines.push(`game ${stamped.event.type} ${tostring(stamped.event.bumps)}`);
    },
    frame: () => {
        framesSeen++;
        if (throwNextFrame) {
            throwNextFrame = false;
            throw new Error("frame hook failed on purpose");
        }
    },
});

/** Returns the events seen so far, one per line, and forgets them. */
function takeEvents(): string {
    const text = eventLines.join("\n");
    eventLines.length = 0;
    return text;
}

/** Returns the ticks the rules have run. */
function ticks(): number {
    return app.host.ticks;
}

/** Returns the frames the frame hook has seen. */
function frames(): number {
    return framesSeen;
}

/** Makes the frame hook throw once. */
function failNextFrame(): void {
    throwNextFrame = true;
}

/** Dispatches an action the rules reject; returns whether it was accepted. */
function refuse(): boolean {
    return app.dispatch({ type: "refuse" });
}

/**
 * Moves the start box: a sprite of the given colour at x, y.
 *
 * @param x - Screen x.
 * @param y - Screen y.
 */
function moveBox(x: number, y: number): void {
    if (box !== undefined) {
        box.position = { x, y };
    }
}

/** Creates ten nodes under one parent and returns the parent's handle. */
function makeTree(): number {
    const parent = createSprite("world", { size: { x: 1, y: 1 } });
    for (let index = 0; index < 9; index++) {
        createSprite(parent, { size: { x: 1, y: 1 } });
    }
    return parent.handle;
}

/**
 * Destroys a node by handle.
 *
 * @param handle - A handle makeTree returned.
 */
function destroyTree(handle: number): void {
    // a fixture only: games keep their ViewNode
    cogs_native.node_destroy(handle as cogs_native.NodeHandle);
}

/** Starts a fade on the box and a timer, logging each as it finishes. */
function startTweens(): void {
    box?.tween({ opacity: 0.5 }, { duration: 0.1 }).onFinish(() => eventLines.push("fade finished"));
    wait(0.2).onFinish(() => eventLines.push("timer finished"));
    const cancelled = wait(0.05).onFinish(() => eventLines.push("cancelled timer finished"));
    cancelled.cancel();
}

/** Returns the box's opacity. */
function boxOpacity(): number {
    return box?.opacity ?? -1;
}

/** Reports a scene stack for the exit summary. */
function reportScenes(): void {
    cogs_native.debug_scene_stack(["title", "play \"one\""]);
}

/** Pauses or resumes the clock for a menu. */
function setMenuPause(paused: boolean): void {
    if (paused) {
        clock.pause("menu");
    } else {
        clock.resume("menu");
    }
}

/** Returns a texture's state after loading it into a new scope, then releases the scope. */
function loadAndRelease(): string {
    const scope = assets.createScope();
    const texture = assets.loadTexture("sprites/cog", scope);
    const state = assets.state(texture);
    assets.releaseScope(scope);
    return `${state} ${assets.state(texture)}`;
}

/** Draws a text node, to check a font handle crosses. */
function makeLabel(): number {
    const font = assets.loadFont("fonts/inter");
    return createText("screen", { font, text: "hi", size: 8 }).handle;
}

export {
    boxOpacity,
    destroyTree,
    failNextFrame,
    frames,
    loadAndRelease,
    makeLabel,
    makeTree,
    moveBox,
    moveDestroyedNode,
    refuse,
    reportScenes,
    setMenuPause,
    startTweens,
    takeEvents,
    ticks,
    useTextureAsNode,
};
