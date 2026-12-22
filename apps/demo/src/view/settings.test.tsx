import { input, startGame } from "@cogs/engine";
import { beforeEach, describe, expect, installFakeNatives, it } from "@cogs/engine/testing";
import type { FakeNatives } from "@cogs/engine/testing";

import { controls, settings } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import { controlsScreen, settingsScreen } from "./settings";

let fake: FakeNatives = installFakeNatives();
fake.restore();

/** Opens one of the screens on fresh settings and controls. */
function open(screen: "settings" | "controls"): void {
    fake.restore();
    fake = installFakeNatives();
    startGame({
        id: "cog-catcher",
        title: "Cog Catcher",
        designSize: { width: 1280, height: 720 },
        controls,
        settings,
        game: cogCatcherGame,
        scenes: [settingsScreen, controlsScreen],
        controller: () => [screen],
    });
    fake.runFrame();
}

/** Returns every node under the screen root showing a text, in the order they are drawn. */
function showing(text: string): number[] {
    const found: number[] = [];
    const visit = (handle: number): void => {
        const node = fake.node(handle);
        if (node?.text === text) {
            found.push(handle);
        }
        node?.children.forEach((child) => visit(child));
    };
    fake.rootChildren("screen").forEach((child) => visit(child));
    return found;
}

/** Clicks the button or toggle with a text on it, the first unless told which. */
function click(text: string, which = 0): void {
    let handle = showing(text)[which] ?? 0;
    while (handle !== 0 && fake.node(handle)?.interactive !== true) {
        handle = fake.node(handle)?.parent ?? 0;
    }
    if (handle === 0) {
        error(`nothing to click says "${text}"`, 2);
    }
    fake.fireUi(handle, "uiClick");
    fake.runFrame();
}

/** Presses what a capture is waiting for. */
function press(binding: string): void {
    fake.runFrame({ events: [{ type: "inputCaptured", binding }] });
}

/** Returns the bindings in force for an action. */
function bound(action: string): string[] {
    return fake.bindings.filter((binding) => binding.action === action).map((binding) => binding.source);
}

const LEFT_KEY = "<Left>";
const LEFT_PAD = "<pad:dpad_left> / <axis:left_x->";
const CAPTURING = "Press a key for: Move left";

describe("the controls page", () => {
    beforeEach(() => open("controls"));

    it("binds the next key pressed and shows the preset as Custom", () => {
        click(LEFT_KEY);
        expect(fake.capturing).toBe("keyboard");
        expect(showing(CAPTURING)).toHaveLength(1);
        press("Q");
        expect(showing(CAPTURING)).toHaveLength(0);
        expect(showing("<Q>")).toHaveLength(1);
        expect(bound("left")).toEqual(["Q", "pad:dpad_left", "axis:left_x-"]);
        expect(showing("Custom")).toHaveLength(1);
        expect(showing("D-pad and stick")).toHaveLength(1);
    });

    it("binds a controller button, keeping the action's other one", () => {
        click(LEFT_PAD);
        expect(fake.capturing).toBe("controller");
        press("pad:west");
        expect(showing("<pad:west> / <axis:left_x->")).toHaveLength(1);
        expect(bound("left")).toEqual(["Left", "pad:west", "axis:left_x-"]);
    });

    it("changes nothing when cancelled from either device or the button", () => {
        const before = input.selection();
        click(LEFT_KEY);
        press("Escape");
        expect(showing(CAPTURING)).toHaveLength(0);
        click(LEFT_PAD);
        press("pad:east");
        click(LEFT_KEY);
        click("Cancel");
        expect(showing(CAPTURING)).toHaveLength(0);
        expect(fake.capturing).toBe(undefined);
        expect(input.selection()).toEqual(before);
    });

    it("swaps with the action that has the binding, pause included", () => {
        click(LEFT_KEY);
        press("P");
        expect(showing("<P>")).toHaveLength(1);
        expect(showing("<Left> / <Escape>")).toHaveLength(1);
    });

    it("goes through each device's presets, round the ends, dropping changes", () => {
        click(">");
        expect(showing("WASD")).toHaveLength(1);
        expect(bound("left")).toEqual(["A", "pad:dpad_left", "axis:left_x-"]);
        click(">", 1);
        expect(showing("Shoulders")).toHaveLength(1);
        expect(bound("right")).toEqual(["D", "pad:right_shoulder"]);
        click("<A>");
        press("Z");
        click("<");
        expect(showing("Custom")).toHaveLength(0);
        expect(showing("Arrow keys")).toHaveLength(1);
    });

    it("resets one device and leaves the other", () => {
        click(">");
        click(">", 1);
        click("Reset Keyboard");
        expect(showing("Arrow keys")).toHaveLength(1);
        expect(showing("Shoulders")).toHaveLength(1);
    });

    it("saves each change for the next start", () => {
        click(LEFT_KEY);
        press("Q");
        fake.runFrame({ delta: 1 });
        expect(string.find(fake.files.get("settings.json") ?? "", '"Q"', 1, true)[0]).toBeTruthy();
    });

    it("lays out again for a narrow window with everything still there", () => {
        fake.metrics.pixelWidth = 390;
        fake.runFrame({ events: [{ type: "resize" }] });
        click(LEFT_KEY);
        press("Q");
        expect(bound("left")).toEqual(["Q", "pad:dpad_left", "axis:left_x-"]);
    });
});

describe("the settings page", () => {
    beforeEach(() => open("settings"));

    /** Presses right on the slider whose value reads a text, which is after it when narrow and before it when wide. */
    function stepUp(value: string): void {
        const row = fake.node(showing(value)[0] ?? 0)?.parent ?? 0;
        const slider = fake.node(row)?.children.find((child) => fake.node(child)?.focusable === true) ?? 0;
        fake.fireUi(slider, "uiNav", { direction: "right" });
        fake.runFrame();
    }

    it("sets the volume and the UI scale", () => {
        settings.set("audio.masterVolume", 0.5);
        settings.set("ui.scale", 1);
        open("settings");
        settings.set("audio.masterVolume", 0.5);
        fake.runFrame();
        stepUp("50%");
        expect(fake.masterVolume).toBe(0.6);
        stepUp("100%");
        expect(fake.metrics.uiScale).toBe(1.25);
        expect(showing("125%")).toHaveLength(1);
    });

    it("offers fullscreen only where there is one", () => {
        settings.set("display.fullscreen", false);
        fake.runFrame();
        click("Fullscreen");
        expect(fake.fullscreen).toBe(true);
        const supported = fake.supported;
        expect(showing("Fullscreen")).toHaveLength(1);
        supported.delete("fullscreen");
        fake.metrics.pixelWidth = 390;
        fake.runFrame({ events: [{ type: "resize" }] });
        expect(showing("Fullscreen")).toHaveLength(0);
    });
});
