// The scripted app fixture: starts a game in the engine and exports functions the C++ tests call
// to drive it and read what happened.

import { assets, clock, createNode, createSprite, createText, defineControls, log, setUiScale, startGame, viewMetrics, wait } from "@cogs/engine";
import type { AppInputEvent, ViewMetrics, ViewNode } from "@cogs/engine";

import { counterGame } from "./counter";
import { moveDestroyedNode, useTextureAsNode } from "./misuse";

const eventLines: string[] = [];
let framesSeen = 0;
let throwNextFrame = false;
let box: ViewNode | undefined;
let startMetrics = "";
let frame: ViewNode | undefined;

const DESIGN_SIZE = { width: 64, height: 64 };

/** Fits the design area to the window, centred, as the world's is. */
function fitFrame(): void {
    const { width, height } = viewMetrics();
    const scale = Math.min(width / DESIGN_SIZE.width, height / DESIGN_SIZE.height);
    if (frame !== undefined) {
        frame.position = { x: (width - DESIGN_SIZE.width * scale) / 2, y: (height - DESIGN_SIZE.height * scale) / 2 };
        frame.scale = { x: scale, y: scale };
    }
}

/**
 * Describes a window's measurements, rounded: dp of pixels, then the UI scale and safe insets.
 *
 * @param metrics - The measurements.
 */
function describeSizes(metrics: ViewMetrics): string {
    const { width, height, pixelWidth, pixelHeight, displayScale, uiScale } = metrics;
    const numbers = [width, height, pixelWidth, pixelHeight].map((length) => tostring(Math.round(length)));
    const insets = [metrics.safeLeft, metrics.safeTop, metrics.safeRight, metrics.safeBottom].map((inset) => tostring(Math.round(inset)));
    const scales = `${string.format("%.2f", displayScale)} ${string.format("%.2f", uiScale)}`;
    return `${numbers[0] ?? ""}x${numbers[1] ?? ""} of ${numbers[2] ?? ""}x${numbers[3] ?? ""} at ${scales} safe ${insets.join(",")}`;
}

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
            return `resize ${describeSizes(event)}`;
        case "backgrounded":
        case "foregrounded":
        case "gamepadConnected":
        case "gamepadDisconnected":
            return event.type;
        case "inputDevice":
            return `inputDevice ${event.device}`;
    }
}

const app = startGame({
    id: "scripted-fixture",
    title: "Scripted fixture",
    designSize: DESIGN_SIZE,
    controls: defineControls({
        contexts: { play: ["jump", "bump", "probe"] },
        presets: { keyboard: [{ id: "standard", bindings: { jump: ["Space", "mouse:right"], bump: ["B"], probe: ["F1", "`"] } }] },
    }),
    game: counterGame,
    seed: 7,
    start: () => {
        startMetrics = describeSizes(viewMetrics());
        frame = createNode("screen");
        fitFrame();
        box = createSprite(frame, { size: { x: 16, y: 16 }, position: { x: 32, y: 32 }, tint: { r: 0, g: 1, b: 0, a: 1 } });
    },
    input: (running, event) => {
        eventLines.push(describeEvent(event));
        if (event.type === "resize") {
            fitFrame();
        }
        if (event.type === "actionPressed" && event.action === "bump") {
            running.dispatch({ type: "bump" });
        }
        // tools/verify.py checks which input a debug build keeps for its own windows
        if (event.type === "pointerDown" || (event.type === "actionPressed" && (event.action === "probe" || event.action === "bump"))) {
            log(`fixture: ${describeEvent(event)}`);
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
 * @param x - Design x.
 * @param y - Design y.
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

/** Pauses or resumes the clock as a debug tool does. */
function setDebugPause(paused: boolean): void {
    if (paused) {
        clock.pause("debug");
    } else {
        clock.resume("debug");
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

/** Returns the window's measurements as start() read them. */
function metricsAtStart(): string {
    return startMetrics;
}

/**
 * Sets the UI scale and returns the measurements that gives.
 *
 * @param scale - The scale asked for.
 */
function changeUiScale(scale: number): string {
    setUiScale(scale);
    return describeSizes(viewMetrics());
}

/** Gives a node a box, takes its size away and gives it another; returns the sizes it reported. */
function dressNode(): string {
    const node = createNode("screen");
    const describeSize = (): string => {
        const size = node.size;
        return size === undefined ? "none" : `${tostring(Math.round(size.x))}x${tostring(Math.round(size.y))}`;
    };
    const sizes = [describeSize()];
    node.setSize({ x: 40, y: 20 });
    sizes.push(describeSize());
    node.setBox({ fill: { r: 1, g: 0, b: 0, a: 1 }, cornerRadius: 4, borderWidth: 2, borderColor: { r: 0, g: 0, b: 1, a: 1 } });
    node.setSize(undefined);
    sizes.push(describeSize());
    node.setSize({ x: 30, y: 10 });
    return sizes.join(" ");
}

export {
    boxOpacity,
    changeUiScale,
    destroyTree,
    dressNode,
    failNextFrame,
    frames,
    loadAndRelease,
    makeLabel,
    makeTree,
    metricsAtStart,
    moveBox,
    moveDestroyedNode,
    refuse,
    reportScenes,
    setDebugPause,
    setMenuPause,
    startTweens,
    takeEvents,
    ticks,
    useTextureAsNode,
};
