import { checkInputLabels, input, installControls } from "../app/input";
import { defineControls, rebindControls } from "../controls/controls";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { Fragment, h, mountUi, useState } from "../ui";
import type { UiNode } from "../ui";
import { checkFocusVisibility } from "../ui/behaviours";
import { flushUi } from "../ui/root";
import type { ViewColor } from "../view";
import { Button } from "./button";
import { Hint } from "./hint";
import { Image } from "./image";
import { Label } from "./label";
import { Modal } from "./modal";
import { Panel } from "./panel";
import { Slider } from "./slider";
import { defineStrings } from "./strings";
import { defaultTheme, defineTheme, ThemeProvider } from "./theme";
import type { ThemeColor } from "./theme";
import { Toggle } from "./toggle";

const COG = 7 as cogs_native.TextureHandle;

let fake: FakeNatives;
let calls: string[] = [];

/** Starts a test afresh; each describe registers it, as a hook outside one runs for every file's tests. */
function reset(): void {
    fake = installFakeNatives();
    calls = [];
}

/** Returns a handler that records its name. */
function note(name: string): (this: void) => void {
    return () => {
        calls.push(name);
    };
}

/** Returns a node of the first root mounted, by the child's index at each step down. */
function nodeAt(...path: number[]): number {
    let handle = fake.rootChildren("screen")[0] ?? 0;
    for (const index of path) {
        handle = fake.node(handle)?.children[index] ?? 0;
    }
    return handle;
}

/** Returns a colour as the fake keeps it. */
function channels(color: ViewColor): [number, number, number, number] {
    return [color.r, color.g, color.b, color.a];
}

/** Returns a default colour as the fake keeps it. */
function token(name: ThemeColor): [number, number, number, number] {
    return channels(defaultTheme.colors[name]);
}

describe("theme", () => {
    beforeEach(reset);

    it("keeps the default for every token not given", () => {
        const theme = defineTheme({ text: { body: 20 }, sounds: { focus: false } });
        expect(theme.text).toEqual({ ...defaultTheme.text, body: 20 });
        expect(theme.sounds).toEqual({ press: defaultTheme.sounds.press, focus: false });
        expect(theme.colors).toEqual(defaultTheme.colors);
    });

    it("restyles what is inside its provider when it changes", () => {
        const green = { r: 0, g: 1, b: 0, a: 1 };
        const screen = (theme: typeof defaultTheme): UiNode => <ThemeProvider theme={theme}><Label>Hi</Label></ThemeProvider>;
        const root = mountUi("screen", screen(defineTheme({ text: { body: 20 } })));
        expect(fake.node(nodeAt(0))?.textSize).toBe(20);
        root.update(screen(defineTheme({ colors: { text: green } })));
        expect(fake.node(nodeAt(0))?.textSize).toBe(defaultTheme.text.body);
        expect(fake.node(nodeAt(0))?.tint).toEqual(channels(green));
    });
});

describe("label, panel and image", () => {
    beforeEach(reset);

    it("take their look from tokens and their layout from props", () => {
        mountUi("screen", (
            <Panel padding="large" direction="row" width={300}>
                <Label variant="title" color="textMuted" textAlign="right" wrap={false}>Score {3}</Label>
                <Image texture={COG} width={32} height={24} tint="primary" />
                <Image texture={COG} width={32} height={24} />
            </Panel>
        ));
        const panel = fake.node(nodeAt(0));
        expect(panel?.tint).toEqual(token("surface"));
        expect(panel?.box?.cornerRadius).toBe(defaultTheme.radius.large);
        expect(panel?.layout).toEqual({
            padding: defaultTheme.spacing.large,
            gap: defaultTheme.spacing.small,
            direction: "row",
            width: 300,
        });
        const label = fake.node(nodeAt(0, 0));
        expect([label?.text, label?.textSize, label?.textAlign, label?.wrap]).toEqual(["Score 3", defaultTheme.text.title, "right", false]);
        expect(label?.tint).toEqual(token("textMuted"));
        const image = fake.node(nodeAt(0, 1));
        expect([image?.texture, image?.layout?.width, image?.layout?.height]).toEqual([COG, 32, 24]);
        expect(image?.tint).toEqual(token("primary"));
        expect(fake.node(nodeAt(0, 2))?.tint).toEqual([1, 1, 1, 1]);
    });
});

describe("button", () => {
    beforeEach(reset);

    it("shows idle, hover and pressed, and is big enough for a finger", () => {
        mountUi("screen", <Button label="Play" onPress={note("play")} />);
        const button = nodeAt(0);
        const fill = () => fake.node(button)?.tint;
        expect(fill()).toEqual(token("primary"));
        expect([fake.node(button)?.layout?.minWidth, fake.node(button)?.layout?.minHeight]).toEqual([44, 44]);
        expect(fake.node(nodeAt(0, 0))?.tint).toEqual(token("onPrimary"));
        fake.fireUi(button, "uiEnter");
        expect(fill()).toEqual(token("primaryHover"));
        fake.fireUi(button, "uiPress");
        expect(fill()).toEqual(token("primaryPressed"));
        fake.fireUi(button, "uiRelease");
        fake.fireUi(button, "uiLeave");
        expect(fill()).toEqual(token("primary"));
        expect(calls).toEqual([]);
    });

    it("shrinks while pressed, and clicks with the theme's sound", () => {
        mountUi("screen", <Button label="Play" onPress={note("play")} />);
        const button = nodeAt(0);
        const scales = () => fake.tweens.map((tween) => `${tween.property} ${tween.to[0]}`);
        expect(scales()).toEqual([]);
        fake.fireUi(button, "uiPress");
        expect(scales()).toEqual(["scale 0.96"]);
        expect(fake.tweens[0]?.duration).toBe(defaultTheme.motion.fast);
        fake.tweens = [];
        fake.fireUi(button, "uiRelease");
        expect(scales().pop()).toBe("scale 1");
        expect(fake.sounds).toEqual([]);
        fake.fireUi(button, "uiClick");
        expect(fake.sounds).toEqual([defaultTheme.sounds.press]);
        expect(calls).toEqual(["play"]);
    });

    it("rings and sounds the focus only for keys and controllers, and confirms with a pulse", () => {
        mountUi("screen", <Button label="Play" onPress={note("play")} autoFocus />);
        const button = nodeAt(0);
        const ring = () => fake.node(button)?.box?.borderWidth;
        fake.fireUi(button, "uiFocus");
        expect([ring(), fake.sounds.length]).toEqual([0, 0]);
        fake.fireUi(button, "uiBlur");
        fake.focusVisible = true;
        checkFocusVisibility();
        flushUi();
        fake.fireUi(button, "uiFocus");
        expect(ring()).toBe(3);
        expect(fake.node(button)?.box?.borderColor).toEqual(token("focusRing"));
        expect(fake.sounds).toEqual([defaultTheme.sounds.focus]);
        fake.fireUi(button, "uiConfirm");
        expect(calls).toEqual(["play"]);
        expect(fake.tweens.map((tween) => tween.to[0])).toEqual([1]);
    });

    it("does nothing while disabled", () => {
        mountUi("screen", <Button label="Play" onPress={note("play")} disabled />);
        const button = nodeAt(0);
        fake.fireUi(button, "uiEnter");
        fake.fireUi(button, "uiPress");
        expect(fake.node(button)?.tint).toEqual(token("disabled"));
        expect(fake.node(nodeAt(0, 0))?.tint).toEqual(token("onDisabled"));
        expect(fake.node(button)?.focusable).toBe(false);
        fake.fireUi(button, "uiRelease");
        fake.fireUi(button, "uiClick");
        expect([calls.length, fake.sounds.length, fake.tweens.length]).toEqual([0, 0, 0]);
    });

    it("is silent with a theme that has no sounds", () => {
        const quiet = defineTheme({ sounds: { press: false } });
        mountUi("screen", <ThemeProvider theme={quiet}><Button label="Play" onPress={note("play")} /></ThemeProvider>);
        fake.fireUi(nodeAt(0), "uiClick");
        expect([calls.length, fake.sounds.length]).toEqual([1, 0]);
    });
});

describe("modal", () => {
    beforeEach(reset);

    /** A button, and the modal while it is open. */
    function Screen(): UiNode {
        const [open, setOpen] = useState(true);
        const close = (): void => {
            calls.push("closed");
            setOpen(false);
        };
        return (
            <>
                <Button label="Under" onPress={note("under")} />
                {open && <Modal title="Sure?" onClose={close}><Button label="Yes" onPress={note("yes")} /></Modal>}
            </>
        );
    }

    /** Mounts the screen and returns the open modal's panel. */
    function openModal(): number {
        mountUi("screen", <Screen />);
        return nodeAt(2, 0);
    }

    it("covers the window, unsafe parts too, and confines input to its panel", () => {
        const panel = openModal();
        const backdrop = fake.node(nodeAt(1));
        expect(backdrop?.tint).toEqual(token("scrim"));
        expect(backdrop?.layout).toEqual({ edgeToEdge: true, width: "100%", height: "100%" });
        expect(fake.node(nodeAt(2))?.layout?.edgeToEdge).toBe(undefined);
        expect(cogs_native.ui_scope()).toBe(panel);
        expect(cogs_native.ui_focus(nodeAt(0) as cogs_native.NodeHandle)).toBe(false);
        expect(cogs_native.ui_focus(nodeAt(2, 0, 1) as cogs_native.NodeHandle)).toBe(true);
        expect(fake.node(nodeAt(2, 0, 0))?.text).toBe("Sure?");
        expect(fake.tweens.map((tween) => `${tween.node} ${tween.property}`)).toEqual([nodeAt(1), nodeAt(2)].map((node) => `${node} opacity`));
    });

    it("closes on a press outside", () => {
        fake.fireUi(openModal(), "uiOutside");
        expect(calls).toEqual(["closed"]);
        expect(fake.node(nodeAt())?.children).toHaveLength(1);
    });

    it("closes on cancel, with or without something focused inside", () => {
        fake.fireUi(openModal(), "uiCancel");
        expect(calls).toEqual(["closed"]);
        reset();
        openModal();
        fake.fireUi(nodeAt(2, 0, 1), "uiCancel");
        expect(calls).toEqual(["closed"]);
    });

    it("stays open for a press inside", () => {
        openModal();
        fake.fireUi(nodeAt(2, 0, 1), "uiClick");
        expect(calls).toEqual(["yes"]);
    });
});

describe("toggle", () => {
    beforeEach(reset);

    /** A toggle that keeps its own value. */
    function Switch(props: { disabled?: boolean }): UiNode {
        const [on, setOn] = useState(false);
        const change = (value: boolean): void => {
            calls.push(`${value}`);
            setOn(value);
        };
        return <Toggle label="Music" value={on} onChange={change} disabled={props.disabled} />;
    }

    /** Returns the colours of the track and its knob, and where the knob is. */
    function look(): unknown[] {
        const track = fake.node(nodeAt(0, 1));
        return [track?.tint, fake.node(nodeAt(0, 1, 0))?.tint, track?.layout?.alignX];
    }

    it("flips on a click or a confirm, and shows which way it is", () => {
        mountUi("screen", <Switch />);
        const toggle = nodeAt(0);
        expect(look()).toEqual([token("surfaceBorder"), token("textMuted"), "left"]);
        fake.fireUi(toggle, "uiClick");
        expect(look()).toEqual([token("primary"), token("onPrimary"), "right"]);
        fake.fireUi(toggle, "uiConfirm");
        expect(calls).toEqual(["true", "false"]);
        expect(fake.sounds).toEqual([defaultTheme.sounds.press, defaultTheme.sounds.press]);
        expect(fake.node(toggle)?.layout?.minHeight).toBe(44);
    });

    it("does nothing while disabled", () => {
        mountUi("screen", <Switch disabled />);
        fake.fireUi(nodeAt(0), "uiClick");
        expect(look()).toEqual([token("disabled"), token("onDisabled"), "left"]);
        expect(fake.node(nodeAt(0))?.focusable).toBe(false);
        expect(calls).toEqual([]);
    });
});

describe("slider", () => {
    beforeEach(reset);

    /** A slider that keeps its own value, from 0 to 10. */
    function Level(props: { start: number; step?: number; disabled?: boolean }): UiNode {
        const [value, setValue] = useState(props.start);
        const change = (next: number): void => {
            calls.push(`change ${next}`);
            setValue(next);
        };
        const commit = (kept: number): void => {
            calls.push(`commit ${kept}`);
        };
        return <Slider value={value} min={0} max={10} step={props.step ?? 1} onChange={change} onCommit={commit} disabled={props.disabled} />;
    }

    /** Mounts a level whose thumb travels from x 112 to x 312, and returns it. */
    function mountLevel(element: UiNode): number {
        mountUi("screen", element);
        fake.setBox(nodeAt(0, 0), { x: 100, y: 0, width: 224, height: 24 });
        return nodeAt(0);
    }

    /** Returns the filled and empty parts of the rail. */
    function rail(): unknown[] {
        return [fake.node(nodeAt(0, 0, 0))?.layout?.width, fake.node(nodeAt(0, 0, 2))?.layout?.width];
    }

    it("takes the value where the track is pressed, and commits it on release", () => {
        const slider = mountLevel(<Level start={0} />);
        fake.fireUi(slider, "uiPress", { x: 163 });
        expect(calls).toEqual(["change 3"]);
        expect(rail()).toEqual(["30.0%", "70.0%"]);
        fake.fireUi(slider, "uiRelease", { x: 163 });
        expect(calls).toEqual(["change 3", "commit 3"]);
    });

    it("follows the drag of the pointer that pressed it, clamped to its ends", () => {
        const slider = mountLevel(<Level start={5} />);
        fake.fireUi(slider, "uiPress", { x: 212 });
        fake.fireUi(slider, "uiPress", { id: 1, x: 112 });
        fake.fireUi(slider, "uiDragStart", { x: 240 });
        fake.fireUi(slider, "uiDrag", { id: 1, x: 112 });
        fake.fireUi(slider, "uiDrag", { x: 900 });
        fake.fireUi(slider, "uiDrag", { x: -50 });
        fake.fireUi(slider, "uiRelease", { id: 1 });
        fake.fireUi(slider, "uiDragEnd", { x: -50 });
        fake.fireUi(slider, "uiRelease", { x: -50 });
        expect(calls).toEqual(["change 6", "change 10", "change 0", "commit 0"]);
    });

    it("snaps to its steps, and reaches a maximum between them", () => {
        const slider = mountLevel(<Level start={0} step={3} />);
        fake.fireUi(slider, "uiPress", { x: 190 });
        fake.fireUi(slider, "uiDragStart", { x: 312 });
        expect(calls).toEqual(["change 3", "change 10"]);
    });

    it("steps left and right by key without moving the focus, and passes up and down", () => {
        const slider = mountLevel(<Level start={9} />);
        fake.fireUi(slider, "uiNav", { direction: "right" });
        fake.fireUi(slider, "uiNav", { direction: "right" });
        fake.fireUi(slider, "uiNav", { direction: "left" });
        expect(calls).toEqual(["change 10", "commit 10", "change 9", "commit 9"]);
        expect(fake.sounds).toEqual([defaultTheme.sounds.press, defaultTheme.sounds.press]); // a step each
        expect(fake.focusMoves).toEqual([]);
        fake.fireUi(slider, "uiNav", { direction: "up" });
        fake.fireUi(slider, "uiNav", { direction: "down" });
        expect(fake.focusMoves).toEqual(["up", "down"]);
    });

    it("steps by key from a maximum between its steps back onto them", () => {
        const slider = mountLevel(<Level start={10} step={3} />);
        fake.fireUi(slider, "uiNav", { direction: "left" });
        fake.fireUi(slider, "uiNav", { direction: "left" });
        fake.fireUi(slider, "uiNav", { direction: "right" });
        fake.fireUi(slider, "uiNav", { direction: "right" });
        expect(calls).toEqual(["change 9", "commit 9", "change 6", "commit 6", "change 9", "commit 9", "change 10", "commit 10"]);
    });

    it("does nothing while disabled", () => {
        const slider = mountLevel(<Level start={5} disabled />);
        fake.fireUi(slider, "uiPress", { x: 112 });
        fake.fireUi(slider, "uiDragStart", { x: 312 });
        fake.fireUi(slider, "uiRelease", { x: 312 });
        fake.fireUi(slider, "uiNav", { direction: "left" });
        expect(calls).toEqual([]);
        expect(fake.node(slider)?.focusable).toBe(false);
    });
});

describe("hint", () => {
    beforeEach(reset);

    const controls = defineControls({
        contexts: { play: ["pause"] },
        presets: {
            keyboard: [{ id: "standard", bindings: { pause: ["P"] } }],
            controller: [{ id: "standard", bindings: { pause: ["pad:start"] } }],
        },
    });
    const { t } = defineStrings({ pause: "{button} pauses" });

    /** Returns the hint's text, or nothing when it shows none. */
    function shown(): string | undefined {
        checkInputLabels();
        flushUi();
        return fake.node(nodeAt(0))?.text;
    }

    it("names the binding on the device used last, and nothing on touch", () => {
        installControls(controls);
        mountUi("screen", <Hint action="pause" text={(button) => t("pause", { button })} />);
        expect(shown()).toBe("<P> pauses");
        fake.device = "controller";
        expect(shown()).toBe("<pad:start> pauses");
        fake.device = "touch";
        expect(shown()).toBe(undefined);
        fake.device = "keyboard";
        input.apply(rebindControls(controls, input.selection(), "keyboard", "pause", "Q"));
        expect(shown()).toBe("<Q> pauses");
    });
});
