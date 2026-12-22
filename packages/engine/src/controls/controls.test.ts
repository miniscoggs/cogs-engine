import { describe, expect, it } from "../testing";
import {
    controlsAreCustom,
    controlsBindings,
    defaultControls,
    defineControls,
    rebindControls,
    resetControls,
    resolveControls,
} from "./controls";

const controls = defineControls({
    contexts: { play: ["left", "right", "jump"], menu: ["pause"] },
    presets: {
        keyboard: [
            { id: "arrows", bindings: { left: ["Left", "A"], right: ["Right"], jump: ["Space", "touch"], pause: ["P"] } },
            { id: "letters", bindings: { left: ["A"], right: ["D"], jump: ["W"], pause: ["P"] } },
        ],
        controller: [{ id: "standard", bindings: { left: ["pad:dpad_left"], jump: ["pad:south"] } }],
    },
});
const start = defaultControls(controls);

describe("defineControls", () => {
    it("lists contexts in id order and gives a device without presets an empty one", () => {
        const plain = defineControls({ contexts: { play: ["go"], aim: ["fire"] }, presets: {} });
        expect(plain.contexts).toEqual([
            { id: "aim", actions: ["fire"] },
            { id: "play", actions: ["go"] },
        ]);
        expect(resolveControls(plain, defaultControls(plain))).toEqual([]);
    });

    it("refuses an action in two contexts and the engine's own names", () => {
        expect(() => defineControls({ contexts: { a: ["go"], b: ["go"] }, presets: {} })).toThrow("\"go\" is in both \"a\" and \"b\"");
        expect(() => defineControls({ contexts: { ui: ["go"] }, presets: {} })).toThrow("the engine's");
        expect(() => defineControls({ contexts: { play: ["ui.up"] }, presets: {} })).toThrow("names an engine action");
    });

    it("makes an unknown action a compile error", () => {
        const presets = { keyboard: [{ id: "standard", bindings: { left: ["Left"] } }] } as const;
        // @ts-expect-error -- "jmup" is in no context
        defineControls({ contexts: { play: ["jump"] }, presets: { keyboard: [{ id: "standard", bindings: { jmup: ["Space"] } }] } });
        // @ts-expect-error -- "jmup" is not one of the controls' actions
        rebindControls(controls, start, "keyboard", "jmup", "Space");
        expect(defineControls({ contexts: { play: ["left"] }, presets }).presets.keyboard).toHaveLength(1);
    });
});

describe("resolveControls", () => {
    it("gives each action its context and both devices' bindings", () => {
        expect(resolveControls(controls, start)).toEqual([
            { action: "pause", context: "menu", source: "P" },
            { action: "left", context: "play", source: "Left" },
            { action: "left", context: "play", source: "A" },
            { action: "left", context: "play", source: "pad:dpad_left" },
            { action: "right", context: "play", source: "Right" },
            { action: "jump", context: "play", source: "Space" },
            { action: "jump", context: "play", source: "touch" },
            { action: "jump", context: "play", source: "pad:south" },
        ]);
    });

    it("follows the chosen preset, and the default for one the game no longer has", () => {
        const letters = { ...start, keyboard: { preset: "letters", overrides: {} } };
        expect(controlsBindings(controls, letters, "keyboard", "jump")).toEqual(["W"]);
        const gone = { ...start, keyboard: { preset: "gone", overrides: { flown: ["F"] } } };
        expect(resolveControls(controls, gone)).toEqual(resolveControls(controls, start));
    });
});

describe("rebindControls", () => {
    it("replaces one binding, leaving the others and the selection it was given", () => {
        const changed = rebindControls(controls, start, "keyboard", "left", "J");
        expect(controlsBindings(controls, changed, "keyboard", "left")).toEqual(["J", "A"]);
        expect(controlsBindings(controls, start, "keyboard", "left")).toEqual(["Left", "A"]);
        expect(changed.controller).toEqual(start.controller);
    });

    it("swaps with an action of the same context that has the binding", () => {
        const changed = rebindControls(controls, start, "keyboard", "right", "A");
        expect(changed.keyboard.overrides).toEqual({ left: ["Left", "Right"], right: ["A"] });
    });

    it("leaves an action of another context with the same binding", () => {
        const changed = rebindControls(controls, start, "keyboard", "left", "P");
        expect(changed.keyboard.overrides).toEqual({ left: ["P", "A"] });
    });

    it("swaps an action's own slots, and adds a binding past the last", () => {
        const swapped = rebindControls(controls, start, "keyboard", "left", "A");
        expect(swapped.keyboard.overrides).toEqual({ left: ["A", "Left"] });
        const added = rebindControls(controls, start, "keyboard", "right", "A", 1);
        expect(added.keyboard.overrides).toEqual({ left: ["Left"], right: ["Right", "A"] });
    });

    it("binds an action the preset leaves out, taking the binding from whoever had it", () => {
        const changed = rebindControls(controls, start, "controller", "right", "pad:south");
        expect(changed.controller.overrides).toEqual({ jump: [], right: ["pad:south"] });
    });

    it("never moves touch, and refuses it and the other device's bindings", () => {
        const changed = rebindControls(controls, start, "keyboard", "jump", "W", 1);
        expect(changed.keyboard.overrides).toEqual({ jump: ["Space", "touch", "W"] });
        expect(() => rebindControls(controls, start, "keyboard", "jump", "touch")).toThrow("cannot be bound");
        expect(() => rebindControls(controls, start, "keyboard", "jump", "pad:south")).toThrow("cannot be bound on the keyboard");
        expect(() => rebindControls(controls, start, "controller", "jump", "W")).toThrow("cannot be bound on the controller");
    });
});

describe("custom controls and reset", () => {
    it("is custom once a binding differs from the preset, and not when put back", () => {
        expect(controlsAreCustom(start, "keyboard")).toBe(false);
        const changed = rebindControls(controls, start, "keyboard", "right", "A");
        expect(controlsAreCustom(changed, "keyboard")).toBe(true);
        expect(controlsAreCustom(changed, "controller")).toBe(false);
        const restored = rebindControls(controls, changed, "keyboard", "right", "Right");
        expect(restored).toEqual(start);
        expect(controlsAreCustom(restored, "keyboard")).toBe(false);
    });

    it("resets one device to its default preset and leaves the other", () => {
        const both = rebindControls(controls, rebindControls(controls, start, "keyboard", "left", "J"), "controller", "left", "pad:west");
        const letters = { ...both, keyboard: { ...both.keyboard, preset: "letters" } };
        const reset = resetControls(controls, letters, "keyboard");
        expect(reset.keyboard).toEqual({ preset: "arrows", overrides: {} });
        expect(reset.controller).toEqual(both.controller);
    });
});
