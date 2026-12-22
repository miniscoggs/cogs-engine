import type { FontHandle } from "../app";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { setUiScale, viewMetrics } from "./metrics";
import { createNode, createText } from "./node";

const font = 1 as FontHandle;

describe("view", () => {
    let fake: FakeNatives;

    // inside the describe: a hook outside one would run before every other file's tests too
    beforeEach(() => {
        fake = installFakeNatives();
    });

    describe("ViewNode", () => {
        it("changes its text without being rebuilt", () => {
            const node = createText("screen", { font, text: "Score 0" });
            node.setText({ font, text: "Score 1" });
            expect(fake.node(node.handle)?.text).toBe("Score 1");
            expect(fake.nodeCount()).toBe(1);
        });

        it("has a size only while given one", () => {
            const node = createNode("screen");
            expect(node.size).toBe(undefined);
            node.setSize({ x: 40, y: 20 });
            expect(node.size).toEqual({ x: 40, y: 20 });
            node.setSize(undefined);
            expect(node.size).toBe(undefined);
        });

        it("has a layout style until it is taken away, and reports the box that gives", () => {
            const node = createNode("screen");
            node.setLayout({ width: "50%", height: "fit", padding: { left: 4 } });
            expect(fake.node(node.handle)?.layout).toEqual({ width: "50%", height: "fit", padding: { left: 4 } });
            fake.setBox(node.handle, { x: 8, y: 16, width: 640, height: 20 });
            expect(node.position).toEqual({ x: 8, y: 16 });
            expect(node.size).toEqual({ x: 640, y: 20 });
            node.setLayout(undefined);
            expect(fake.node(node.handle)?.layout).toBe(undefined);
        });

        it("wraps its text and aligns it by textAlign over horizontal", () => {
            const node = createText("screen", { font, text: "Score", horizontal: "right" });
            expect(fake.node(node.handle)?.textAlign).toBe("right");
            expect(fake.node(node.handle)?.wrap).toBe(true);
            node.setText({ font, text: "Score", horizontal: "right", textAlign: "centre", wrap: false });
            expect(fake.node(node.handle)?.textAlign).toBe("centre");
            expect(fake.node(node.handle)?.wrap).toBe(false);
        });
    });

    describe("viewMetrics", () => {
        it("measures the screen and safe area in dp", () => {
            fake.metrics.displayScale = 2;
            fake.metrics.safeInsets = [0, 88, 0, 40];
            expect(viewMetrics()).toEqual({
                width: 640,
                height: 360,
                pixelWidth: 1280,
                pixelHeight: 720,
                displayScale: 2,
                uiScale: 1,
                safeLeft: 0,
                safeTop: 44,
                safeRight: 0,
                safeBottom: 20,
            });
        });

        it("counts the player's scale, held to its range", () => {
            setUiScale(1.25);
            expect(viewMetrics().width).toBe(1024);
            setUiScale(5);
            expect(viewMetrics().uiScale).toBe(1.5);
        });
    });
});
