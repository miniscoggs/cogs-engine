import { defineGame } from "../rules";
import { defineScene } from "../scenes";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { h, useGameState } from "../ui";
import type { UiNode } from "../ui";
import { defineSettings } from "./settings";
import { startGame } from "./start";
import { defineApp } from "./store";

const FONT = 1 as cogs_native.FontHandle;

interface CountState {
    count: number;
}
const countGame = defineGame({
    stateVersion: 1,
    initial: (): CountState => ({ count: 0 }),
    apply: (state: CountState, action: { type: "add" | "fail" }): never[] => {
        state.count++;
        if (action.type === "fail") {
            throw new Error("rules broken on purpose");
        }
        return [];
    },
    observe: (state: CountState) => state,
    legalActions: () => [{ type: "add" as const }],
    terminal: () => false,
});

describe("recovering from errors", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();
    let calls: string[] = [];
    let broken = false;
    let enterBroken = false;

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        calls = [];
        broken = false;
        enterBroken = false;
    });

    /** Shows the count, or throws while broken. */
    function Count(): UiNode {
        const count = useGameState((state: CountState) => state.count);
        if (broken) {
            throw new Error("render broken on purpose");
        }
        return <text font={FONT}>{count}</text>;
    }

    /** Starts a game with a menu and a play scene over which a panel can open, on the play scene. */
    const launch = () => {
        const app = defineApp({
            initial: () => ({ screens: ["play"] }),
            apply: (state: { screens: string[] }, action: { type: "show"; screens: string[] }) => {
                state.screens = action.screens;
            },
        });
        const settings = defineSettings({ schema: 1, defaults: {} });
        const scene = (id: string) =>
            defineScene(countGame, {
                id,
                assets: { picture: { texture: `${id}/picture` } },
                viewMemory: () => ({ visits: 0 }),
                enter: (ctx) => {
                    if (enterBroken) {
                        throw new Error("enter broken on purpose");
                    }
                    ctx.memory.visits++;
                    calls.push(`${id} ${tostring(ctx.memory.visits)}`);
                    ctx.mount(<Count />);
                },
                exit: () => calls.push(`${id} exit`),
            });
        const game = startGame({
            id: "recover-test",
            title: "Recover",
            designSize: { width: 100, height: 100 },
            game: countGame,
            app,
            settings,
            scenes: [scene("menu"), scene("play"), scene("panel")],
            controller: () => app.state.screens,
            recover: () => app.dispatch({ type: "show", screens: ["menu"] }),
        });
        return { app, game, settings };
    };
    /** Returns the words shown, in every scene. */
    const words = (): string[] => {
        const found: string[] = [];
        const visit = (handle: number): void => {
            const node = fake.node(handle);
            if (node?.text !== undefined) {
                found.push(node.text);
            }
            node?.children.forEach((child) => visit(child));
        };
        fake.rootChildren("screen").forEach((handle) => visit(handle));
        return found;
    };

    it("mounts UI a throw took down again on the first rung", () => {
        const { game } = launch();
        broken = true;
        game.dispatch({ type: "add" });
        expect(words()).toEqual([]);
        broken = false;
        game.recover(1);
        expect(words()).toEqual(["1"]);
        expect(calls).toEqual(["play 1"]);
    });

    it("tries an enter that failed again, and leaves one that fails again for the next rung", () => {
        const { app, game } = launch();
        enterBroken = true;
        app.dispatch({ type: "show", screens: ["menu"] });
        game.recover(1);
        fake.runFrame();
        expect(game.scenes?.stackIds).toEqual([]);
        enterBroken = false;
        game.recover(2);
        expect(game.scenes?.stackIds).toEqual(["menu"]);
        expect(words()).toEqual(["0"]);
    });

    it("rebuilds only the top scene on the second rung, with its memory and assets", () => {
        const { app, game } = launch();
        app.dispatch({ type: "show", screens: ["play", "panel"] });
        const references = fake.assetReferences();
        calls = [];
        game.recover(2);
        expect(calls).toEqual(["panel exit", "panel 2"]);
        expect(game.scenes?.stackIds).toEqual(["play", "panel"]);
        expect(words()).toEqual(["0", "0"]);
        expect(fake.assetReferences()).toBe(references);
    });

    it("goes back to the state before the last action on the third rung, and rebuilds every scene", () => {
        const { app, game } = launch();
        app.dispatch({ type: "show", screens: ["play", "panel"] });
        game.dispatch({ type: "add" });
        game.dispatch({ type: "add" });
        calls = [];
        game.recover(3);
        expect(game.state.count).toBe(1);
        expect(game.host.log).toHaveLength(1);
        expect(calls).toEqual(["panel exit", "play exit", "play 2", "panel 2"]);
        expect(words()).toEqual(["1", "1"]);
    });

    it("builds the views again after the state was replaced in place", () => {
        const { game } = launch();
        const saved = game.host.save();
        game.dispatch({ type: "add" });
        expect(words()).toEqual(["1"]);
        calls = [];
        game.host.restore(saved);
        game.rebuildViews();
        expect(calls).toEqual(["play exit", "play 2"]);
        expect(words()).toEqual(["0"]);
    });

    it("saves the settings and starts the menu afresh on the fourth rung", () => {
        const { app, game, settings } = launch();
        settings.set("audio.masterVolume", 0.5);
        app.dispatch({ type: "show", screens: ["play", "panel"] });
        calls = [];
        game.recover(4);
        expect(game.scenes?.stackIds).toEqual(["menu"]);
        expect(calls).toEqual(["panel exit", "play exit", "menu 1"]);
        expect(string.find(fake.files.get("settings.json") ?? "", "0.5", 1, true)[0] !== undefined).toBe(true);
        app.dispatch({ type: "show", screens: ["play"] });
        expect(calls[calls.length - 1]).toBe("play 1"); // what it remembered may have been the trouble
    });

    it("undoes an action the rules throw on and keeps the app going", () => {
        const { game } = launch();
        game.dispatch({ type: "add" });
        expect(game.dispatch({ type: "fail" })).toBe(false);
        expect(game.state.count).toBe(1);
        fake.runFrame();
        expect(words()).toEqual(["1"]);
    });
});
