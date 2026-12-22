import { defineControls, rebindControls } from "../controls";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { endCapture, input, installControls } from "./input";

const controls = defineControls({
    contexts: { play: ["jump", "look"] },
    presets: {
        keyboard: [{ id: "standard", bindings: { jump: ["touch", "Space"], look: ["drag"] } }],
        controller: [{ id: "standard", bindings: { jump: ["pad:south"] } }],
    },
});

describe("input service", () => {
    let fake: FakeNatives = installFakeNatives();
    let captured: string[] = [];
    fake.restore();

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        captured = [];
        installControls(controls);
    });

    it("binds the default presets, then whatever is applied", () => {
        expect(fake.bindings.map((binding) => binding.source)).toEqual(["touch", "Space", "pad:south", "drag"]);
        const changed = rebindControls(controls, input.selection(), "keyboard", "jump", "W");
        input.apply(changed);
        expect(fake.bindings.map((binding) => binding.source)).toEqual(["touch", "W", "pad:south", "drag"]);
        expect(input.selection()).toEqual(changed);
    });

    it("labels an action for the device used last, never by touch", () => {
        expect(input.label("jump")).toBe("<Space>");
        expect(input.label("look")).toBe(undefined);
        expect(input.label("missing")).toBe(undefined);
        fake.device = "controller";
        expect(input.label("jump")).toBe("<pad:south>");
        fake.device = "touch";
        expect(input.label("jump")).toBe(undefined);
    });

    it("labels the engine's menu actions, and any one binding", () => {
        expect([input.label("ui.confirm"), input.label("ui.cancel")]).toEqual(["<Space>", "<Escape>"]);
        fake.device = "controller";
        expect([input.label("ui.confirm"), input.label("ui.cancel")]).toEqual(["<pad:south>", "<pad:east>"]);
        fake.device = "touch";
        expect(input.label("ui.confirm")).toBe(undefined);
        expect(input.bindingLabel("Left")).toBe("<Left>");
    });

    it("hands a captured binding over once", () => {
        input.capture("controller", (binding) => captured.push(binding ?? "cancelled"));
        expect(fake.capturing).toBe("controller");
        endCapture("pad:west");
        endCapture("pad:east");
        expect(captured).toEqual(["pad:west"]);
    });

    it("tells a capture it was cancelled, by hand or by another capture", () => {
        input.capture("keyboard", (binding) => captured.push(binding ?? "first cancelled"));
        input.capture("keyboard", (binding) => captured.push(binding ?? "second cancelled"));
        expect(fake.capturing).toBe("keyboard");
        input.cancelCapture();
        input.cancelCapture();
        expect(captured).toEqual(["first cancelled", "second cancelled"]);
        expect(fake.capturing).toBe(undefined);
    });
});
