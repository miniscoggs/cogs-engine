import { defineControls, rebindControls } from "../controls";
import { defineGame } from "../rules";
import { defineScene } from "../scenes";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { h } from "../ui";
import { input } from "./input";
import { defineSettings } from "./settings";
import { startGame } from "./start";

const FONT = 1 as cogs_native.FontHandle;
const FILE = "settings.json";

const still = defineGame({
    stateVersion: 1,
    initial: () => ({ moves: 0 }),
    apply: (state: { moves: number }, action: { type: "move" }): never[] => {
        state.moves += action.type === "move" ? 1 : 0;
        return [];
    },
    observe: (state: { moves: number }) => state,
    legalActions: (): { type: "move" }[] => [{ type: "move" }],
    terminal: () => false,
});

const controls = defineControls({
    contexts: { play: ["jump", "duck"] },
    presets: {
        keyboard: [
            { id: "standard", bindings: { jump: ["Space"], duck: ["S"] } },
            { id: "left-handed", bindings: { jump: ["Return"], duck: ["K"] } },
        ],
        controller: [{ id: "standard", bindings: { jump: ["pad:south"], duck: ["pad:east"] } }],
    },
});

/** Makes the game's settings afresh, as a bundle does each time it loads. */
function makeSettings() {
    return defineSettings({ schema: 1, defaults: { "hud.timer": true, "player.name": "ada", "ui.scale": 1.25 } });
}

describe("settings", () => {
    let fake: FakeNatives = installFakeNatives();
    let settings = makeSettings();
    fake.restore();

    /** Shows one of the settings. */
    const Timer = () => <text font={FONT}>{settings.useSetting("hud.timer") ? "timer" : "no timer"}</text>;

    /** Starts the game with new settings on the same files, as the next launch would. */
    const launch = () => {
        const files = new Map(fake.files);
        fake.restore();
        fake = installFakeNatives();
        for (const [name, text] of files) {
            fake.files.set(name, text);
        }
        settings = makeSettings();
        return startGame({
            id: "settings-test",
            title: "Settings test",
            designSize: { width: 100, height: 100 },
            game: still,
            controls,
            settings,
            scenes: [
                defineScene(still, {
                    id: "main",
                    enter: (ctx) => {
                        ctx.mount(<Timer />);
                    },
                }),
            ],
            controller: () => ["main"],
        });
    };
    /** Returns the bindings in force, on both devices. */
    const sources = (): string[] => fake.bindings.map((binding) => binding.source);
    /** Edits the settings file, by a pattern that must match once. */
    const edit = (pattern: string, replacement: string): void => {
        const [text, count] = string.gsub(fake.files.get(FILE) ?? "", pattern, replacement);
        expect(count).toBe(1);
        fake.files.set(FILE, text);
    };

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        launch();
    });

    it("starts on the defaults, the game's over the engine's, and puts the engine's in force", () => {
        expect(settings.outcome).toBe("missing");
        expect(settings.get("hud.timer")).toBe(true);
        expect(settings.get("audio.masterVolume")).toBe(1);
        expect(settings.get("ui.scale")).toBe(1.25);
        expect(fake.metrics.uiScale).toBe(1.25);
        fake.runFrame({ delta: 10 });
        expect(fake.files.size).toBe(0); // nothing changed, so nothing is written
    });

    it("tells the engine at once when one of its settings changes", () => {
        settings.set("audio.masterVolume", 0.3);
        settings.set("ui.scale", 0.75);
        settings.set("display.fullscreen", true);
        expect(fake.masterVolume).toBe(0.3);
        expect(fake.metrics.uiScale).toBe(0.75);
        expect(fake.fullscreen).toBe(true);
    });

    it("loads what was saved and puts it in force", () => {
        settings.set("audio.masterVolume", 0.3);
        settings.set("display.fullscreen", true);
        settings.set("player.name", "grace");
        fake.flush();
        launch();
        expect(settings.outcome).toBe("ok");
        expect(settings.get("player.name")).toBe("grace");
        expect(fake.masterVolume).toBe(0.3);
        expect(fake.fullscreen).toBe(true);
    });

    it("saves half a second after the last change, once", () => {
        settings.set("ui.scale", 1);
        fake.runFrame({ delta: 0.4 });
        settings.set("ui.scale", 1.1);
        fake.runFrame({ delta: 0.4 });
        expect(fake.files.has(FILE)).toBe(false);
        fake.runFrame({ delta: 0.2 });
        expect(fake.files.has(FILE)).toBe(true);
        fake.files.clear();
        settings.set("ui.scale", 1.1); // no change
        fake.runFrame({ delta: 1 });
        expect(fake.files.has(FILE)).toBe(false);
    });

    it("saves at once in the background, when the app closes and for a hot reload", () => {
        const leave: Record<string, () => void> = {
            background: () => {
                fake.runFrame({ delta: 0, events: [{ type: "backgrounded" }] });
            },
            close: () => {
                fake.flush();
            },
            reload: () => {
                fake.save();
            },
        };
        for (const [name, act] of Object.entries(leave)) {
            settings.set("player.name", name);
            act();
            launch();
            expect(settings.get("player.name")).toBe(name);
        }
    });

    it("renders the components that read a setting when it changes", () => {
        const texts = (): (string | undefined)[] => {
            const found: (string | undefined)[] = [];
            const visit = (node: number): void => {
                const text = fake.node(node)?.text;
                if (text !== undefined) {
                    found.push(text);
                }
                fake.node(node)?.children.forEach((child) => {
                    visit(child);
                });
            };
            fake.rootChildren("screen").forEach((node) => {
                visit(node);
            });
            return found;
        };
        fake.runFrame();
        expect(texts()).toEqual(["timer"]);
        settings.set("hud.timer", false);
        expect(texts()).toEqual(["no timer"]);
    });

    it("keeps the default of a setting the file lacks or has with another type", () => {
        settings.set("player.name", "grace");
        settings.set("ui.scale", 1.5);
        fake.flush();
        edit('"ui.scale":1.5', '"ui.scale":"big"');
        edit('"hud.timer":true,', '"gone":true,');
        launch();
        expect(settings.outcome).toBe("ok");
        expect(settings.get("ui.scale")).toBe(1.25);
        expect(settings.get("hud.timer")).toBe(true);
        expect(settings.get("player.name")).toBe("grace");
    });

    it("says when the settings were lost", () => {
        fake.files.set(FILE, "{");
        launch();
        expect(settings.outcome).toBe("defaults");
        expect(settings.get("player.name")).toBe("ada");
    });

    it("refuses a change before startGame, or to a number that is none", () => {
        expect(() => {
            makeSettings().set("hud.timer", false);
        }).toThrow("before startGame");
        expect(() => {
            settings.set("ui.scale", 0 / 0);
        }).toThrow("ui.scale");
    });

    it("saves the choice of controls and puts it back in force", () => {
        input.apply({ ...input.selection(), keyboard: { preset: "left-handed", overrides: {} } });
        input.apply(rebindControls(controls, input.selection(), "controller", "jump", "pad:west"));
        const chosen = input.selection();
        fake.runFrame({ delta: 0.6 });
        launch();
        expect(sources()).toEqual(["Return", "pad:west", "K", "pad:east"]);
        expect(input.selection()).toEqual(chosen);
        fake.files.clear();
        fake.runFrame({ delta: 1 });
        expect(fake.files.has(FILE)).toBe(false); // loading is no change
    });

    it("puts a device back on its default preset when its choice names what is gone", () => {
        const standard = ["Space", "pad:south", "S", "pad:east"];
        const save = (): void => {
            input.apply({
                keyboard: { preset: "left-handed", overrides: {} },
                controller: { preset: "standard", overrides: { jump: ["pad:west"] } },
            });
            fake.flush();
        };
        save();
        edit("left%-handed", "one-handed");
        launch();
        expect(sources()).toEqual(["Space", "pad:west", "S", "pad:east"]);
        save();
        edit('"jump"', '"leap"');
        launch();
        expect(sources()).toEqual(["Return", "pad:south", "K", "pad:east"]);
        save();
        edit('"controls":.*$', '"controls":3,"values":{}}}');
        launch();
        expect(sources()).toEqual(standard);
    });

    it("uses the default controls when the engine cannot read a saved binding", () => {
        input.apply(rebindControls(controls, input.selection(), "keyboard", "jump", "W"));
        fake.flush();
        const natives = cogs_native as unknown as { input_set_bindings: (this: void, bindings: readonly cogs_native.InputBinding[]) => void };
        const real = natives.input_set_bindings;
        // an engine that has never heard of W
        natives.input_set_bindings = (bindings) => {
            if (bindings.some((binding) => binding.source === "W")) {
                throw new Error("'W' is not a key name");
            }
            real(bindings);
        };
        settings = makeSettings();
        startGame({ id: "settings-test", title: "", designSize: { width: 1, height: 1 }, game: still, controls, settings });
        expect(sources()).toEqual(["Space", "pad:south", "S", "pad:east"]);
        expect(input.selection().keyboard.overrides).toEqual({});
    });
});
