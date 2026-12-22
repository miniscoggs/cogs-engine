import { defineGame } from "../rules";
import { defineScene } from "../scenes";
import type { SceneTransition } from "../scenes";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { h, useAppState, useGameState, useState } from "../ui";
import type { UiNode, UiSetState } from "../ui";
import type { AppGame } from "./start";
import { startGame } from "./start";
import { defineApp } from "./store";

const FONT = 1 as cogs_native.FontHandle;

interface PlayState {
    ticks: number;
    score: number;
    items: string[];
    player: { name: string; lives: number };
}
type PlayAction = { type: "tick" } | { type: "score" } | { type: "pick"; item: string } | { type: "hurt" } | { type: "clear" };

const play = defineGame({
    stateVersion: 1,
    tickRate: 60,
    initial: (): PlayState => ({ ticks: 0, score: 0, items: [], player: { name: "ada", lives: 3 } }),
    apply: (state: PlayState, action: PlayAction): never[] => {
        if (action.type === "tick") {
            state.ticks++;
        } else if (action.type === "score") {
            state.score++;
        } else if (action.type === "pick") {
            state.items.push(action.item);
        } else if (action.type === "hurt") {
            state.player.lives--;
        } else {
            state.items = [];
        }
        return [];
    },
    observe: (state: PlayState) => state,
    legalActions: (): PlayAction[] => [{ type: "score" }],
    terminal: () => false,
});

interface Screens {
    stack: string[];
    theme: string;
}
type ScreenAction = { type: "show"; stack: string[] } | { type: "theme"; name: string } | { type: "fail" } | { type: "spoil" };

/** Makes a fresh app store, as a bundle does each time it loads. */
function makeApp() {
    return defineApp({
        initial: (): Screens => ({ stack: ["hud"], theme: "light" }),
        apply: (state: Screens, action: ScreenAction) => {
            if (action.type === "show") {
                state.stack = action.stack;
            } else if (action.type === "theme") {
                state.theme = action.name;
            } else {
                state.theme = "half done";
                if (action.type === "fail") {
                    throw new Error("app broken on purpose");
                }
                (state as unknown as Record<string, unknown>).spoilt = () => undefined;
            }
        },
    });
}

let fake: FakeNatives;
let calls: string[] = [];
let app = makeApp();

/** Starts a test afresh. */
function reset(): void {
    fake = installFakeNatives();
    calls = [];
    app = makeApp();
}

/** Starts the game with a scene for each view, shown as the app's stack says. */
function start(views: Record<string, () => UiNode>, extra: Record<string, { overlay?: boolean; transition?: SceneTransition }> = {}) {
    return startGame({
        id: "store-test",
        title: "Store test",
        designSize: { width: 100, height: 100 },
        game: play,
        app,
        scenes: Object.entries(views).map(([id, View]) =>
            defineScene(play, {
                id,
                contexts: id === "hud" ? [] : ["ui"],
                enter: (ctx) => {
                    ctx.mount(<View />);
                },
                ...extra[id],
            }),
        ),
        controller: () => app.state.stack,
    });
}

/** Returns the handle of the nth focusable node made, in the order made; 0 when there is none. */
function focusable(index: number): number {
    const found: number[] = [];
    const visit = (handle: number): void => {
        if (fake.node(handle)?.focusable === true) {
            found.push(handle);
        }
        fake.node(handle)?.children.forEach((child) => visit(child));
    };
    fake.rootChildren("screen").forEach((child) => visit(child));
    return found[index] ?? 0;
}

/** Shows scenes and runs the frame that follows. */
function show(...stack: string[]): void {
    app.dispatch({ type: "show", stack });
    fake.runFrame();
}

describe("state selectors", () => {
    beforeEach(reset);

    it("render a component only when what it reads changes", () => {
        function Score(): UiNode {
            const score = useGameState((state: PlayState) => state.score);
            calls.push(`score ${score}`);
            return <text font={FONT}>{score}</text>;
        }
        function Items(): UiNode {
            const items = useGameState((state: PlayState) => state.items);
            calls.push(`items ${items.join("+")}`);
            return undefined;
        }
        function Lives(): UiNode {
            const { lives } = useGameState((state: PlayState) => state.player);
            calls.push(`lives ${lives}`);
            return undefined;
        }
        function Seconds(): UiNode {
            const seconds = useGameState((state: PlayState) => Math.floor(state.ticks / 60));
            calls.push(`seconds ${seconds}`);
            return undefined;
        }
        function Theme(): UiNode {
            calls.push(useAppState((state: Screens) => state.theme));
            return undefined;
        }
        const game = start({ hud: () => <box><Score /><Items /><Lives /><Seconds /><Theme /></box> });
        expect(calls).toEqual(["score 0", "items ", "lives 3", "seconds 0", "light"]);
        const after = (act: () => void): string[] => {
            calls = [];
            act();
            return calls;
        };
        expect(after(() => game.dispatch({ type: "score" }))).toEqual(["score 1"]);
        expect(after(() => game.dispatch({ type: "pick", item: "cog" }))).toEqual(["items cog"]); // changed in place
        expect(after(() => game.dispatch({ type: "hurt" }))).toEqual(["lives 2"]);
        expect(after(() => fake.runFrame({ ticks: 59 }))).toEqual([]);
        expect(after(() => fake.runFrame({ ticks: 1 }))).toEqual(["seconds 1"]);
        expect(after(() => app.dispatch({ type: "theme", name: "dark" }))).toEqual(["dark"]);
    });

    it("let a component go whose part of the state has gone", () => {
        function Item(props: { index: number }): UiNode {
            const length = useGameState((state: PlayState) => (state.items[props.index] as string).length);
            calls.push(`item ${length}`);
            return <box />;
        }
        function List(): UiNode {
            const count = useGameState((state: PlayState) => state.items.length);
            return <box>{count > 0 && <Item index={0} />}</box>;
        }
        const game = start({ hud: List });
        game.dispatch({ type: "pick", item: "cog" });
        const before = fake.nodeCount();
        game.dispatch({ type: "clear" });
        expect(fake.nodeCount()).toBe(before - 1);
        expect(calls).toEqual(["item 3"]);
    });

    it("leave the game and the other scenes' components alone when one throws as it renders", () => {
        function Fragile(): UiNode {
            if (useGameState((state: PlayState) => state.score) > 0) {
                throw new Error("render broken on purpose");
            }
            return <box />;
        }
        function Score(): UiNode {
            const score = useGameState((state: PlayState) => state.score);
            calls.push(`score ${score}`);
            return <box />;
        }
        const game = start({ hud: Fragile, menu: Score });
        show("hud", "menu");
        calls = [];
        expect(game.dispatch({ type: "score" })).toBe(true);
        expect(game.host.state.score).toBe(1);
        expect(calls).toEqual(["score 1"]);
    });
});

describe("the app store", () => {
    beforeEach(reset);

    it("has the scenes follow a change at once", () => {
        const game: AppGame<PlayState, PlayAction, never, PlayState, number> = start({ hud: () => <box />, menu: () => <box /> });
        app.dispatch({ type: "show", stack: ["hud", "menu"] });
        expect(game.scenes?.stackIds).toEqual(["hud", "menu"]);
    });

    it("puts the state back when apply throws or leaves something that is not plain data", () => {
        expect(app.dispatch({ type: "fail" })).toBe(false);
        expect(app.dispatch({ type: "spoil" })).toBe(false);
        expect(app.state).toEqual({ stack: ["hud"], theme: "light" });
        expect(app.dispatch({ type: "theme", name: "dark" })).toBe(true);
    });

    it("is carried over a hot reload, with the focus, and gives new fields their first value", () => {
        const menu = () => <box><box focusable /><box key="second" focusable /></box>;
        start({ hud: () => <box />, menu });
        fake.focusVisible = true;
        app.dispatch({ type: "theme", name: "dark" });
        show("hud", "menu");
        fake.focused = focusable(1);
        fake.runFrame();
        const carried = fake.save();
        reset();
        fake.carried = carried;
        const game = start({ hud: () => <box />, menu });
        expect(app.state.theme).toBe("dark");
        expect(game.scenes?.stackIds).toEqual(["hud", "menu"]);
        fake.focusVisible = true;
        fake.runFrame();
        expect(fake.focused).toBe(focusable(1));
        app.restore({ stack: [] });
        expect(app.state).toEqual({ stack: [], theme: "light" });
    });
});

describe("scenes and the focus", () => {
    beforeEach(reset);

    const list = (): UiNode => <box><box focusable /><box focusable /></box>;

    it("makes the top scene the scope and what is under an overlay inert", () => {
        start({ hud: () => <box />, menu: list, tip: list }, { menu: { overlay: true } });
        const flags = () => fake.rootChildren("screen").map((handle) => [fake.node(handle)?.scope, fake.node(handle)?.inert]);
        show("hud", "menu", "tip");
        expect(flags()).toEqual([[false, true], [false, false], [true, false]]);
        expect(fake.node(fake.rootChildren("world")[0] ?? 0)?.inert).toBe(true);
        show("hud", "menu");
        expect(flags()).toEqual([[false, true], [true, false]]);
        show("hud");
        expect(flags()).toEqual([[true, false]]);
    });

    it("focuses the first element, or the one asking for it, for keys but not for a pointer", () => {
        start({ hud: list, first: list, asking: () => <box><box focusable /><box focusable autoFocus /></box> });
        fake.focusVisible = true;
        fake.runFrame();
        expect(fake.focused).toBe(0); // no menu, so its buttons are for pointers
        show("first");
        expect(fake.focused).toBe(focusable(0));
        show("asking");
        expect(fake.focused).toBe(focusable(1));
        fake.focusVisible = false;
        show("first");
        expect(fake.focused).toBe(0);
    });

    it("focuses the element asking for it at the first direction after a pointer opened its scope", () => {
        start({ hud: list, asking: () => <box><box focusable /><box focusable autoFocus /></box> });
        show("asking");
        expect(fake.focused).toBe(0);
        fake.focusVisible = true;
        fake.runFrame({ events: [{ type: "uiNav", direction: "down" }] });
        expect(fake.focused).toBe(focusable(1));
        expect(fake.focusMoves).toEqual([]);
        fake.runFrame({ events: [{ type: "uiNav", direction: "down" }] });
        expect(fake.focusMoves).toEqual(["down"]); // the engine's to move from there
    });

    it("puts the focus back when a scene is uncovered, and when it is built again", () => {
        start({ hud: list, menu: list, over: list });
        fake.focusVisible = true;
        show("menu");
        const second = focusable(1);
        fake.focused = second;
        fake.runFrame();
        show("menu", "over");
        expect(fake.focused).toBe(focusable(2));
        show("menu");
        expect(fake.focused).toBe(second);
        show("hud");
        show("menu");
        expect(fake.focused).toBe(focusable(1));
        expect(fake.focused).not.toBe(second);
    });

    it("puts the focus back on what opened a dialog in the same scene", () => {
        let open: UiSetState<boolean> = () => undefined;
        function Menu(): UiNode {
            const [shown, setShown] = useState(false);
            open = setShown;
            return <box>{list()}{shown && <box key="dialog" scope><box focusable /></box>}</box>;
        }
        start({ hud: () => <box />, menu: Menu });
        fake.focusVisible = true;
        show("menu");
        const opener = focusable(1);
        fake.focused = opener;
        open(true);
        // confirmed in the same frame, so the frame's end is too late to see where the focus was
        fake.runFrame({ events: [{ type: "uiConfirm" }] });
        expect(fake.focused).toBe(focusable(2));
        open(false);
        fake.runFrame();
        expect(fake.focused).toBe(opener);
    });

    it("asks a scene's outermost elements when nothing is focused", () => {
        start({ hud: () => <box onCancel={() => app.dispatch({ type: "show", stack: ["hud", "menu"] })} />, menu: () => <box /> });
        fake.runFrame({ events: [{ type: "uiCancel" }] });
        expect(app.state.stack).toEqual(["hud", "menu"]);
        fake.runFrame({ events: [{ type: "uiNav", direction: "down" }] });
        expect(fake.focusMoves).toEqual(["down"]);
    });

    it("blocks presses during a transition, with all that follows them, but lets a press before it end", () => {
        const record = (name: string) => () => {
            calls.push(name);
        };
        const button = () => <box focusable interactive onPress={record("press")} onRelease={record("release")} onClick={record("click")} />;
        start({ hud: button, menu: button }, { menu: { transition: { kind: "fade", duration: 1 } } });
        const node = focusable(0) as cogs_native.NodeHandle;
        fake.runFrame({ events: [{ type: "uiPress", node, id: 1 }] });
        app.dispatch({ type: "show", stack: ["hud", "menu"] });
        fake.runFrame({
            events: [
                { type: "uiPress", node, id: 2 },
                { type: "uiRelease", node, id: 1 },
                { type: "uiClick", node, id: 1 },
            ],
        });
        expect(calls).toEqual(["press", "release"]);
        fake.runFrame({ delta: 0.6 });
        fake.runFrame({ delta: 0.6 });
        fake.runFrame({ events: [{ type: "uiRelease", node, id: 2 }, { type: "uiClick", node, id: 2 }, { type: "uiPress", node, id: 2 }] });
        expect(calls).toEqual(["press", "release", "press"]);
    });
});
