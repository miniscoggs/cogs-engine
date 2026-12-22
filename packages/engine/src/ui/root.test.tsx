import { startGame } from "../app/start";
import { defineGame } from "../rules";
import { defineScene } from "../scenes";
import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { createNode } from "../view";
import type { ViewColor, ViewNode } from "../view";
import { createContext, Fragment, h, mountUi, useContext, useEffect, useMemo, useReducer, useRef, useState } from "./index";
import type { UiEffectCleanup, UiNode, UiRef, UiSetState } from "./index";
import { flushUi } from "./root";

const FONT = 1 as cogs_native.FontHandle;
const RED: ViewColor = { r: 1, g: 0, b: 0, a: 1 };
const BLUE: ViewColor = { r: 0, g: 0, b: 1, a: 1 };

let fake: FakeNatives;
let calls: string[] = [];

/** Starts a test afresh; each describe registers it, as a hook outside one runs for every file's tests. */
function reset(): void {
    fake = installFakeNatives();
    calls = [];
}

/** Returns the handles inside the first root mounted on the screen, in the engine's order. */
function mountedNodes(): readonly number[] {
    return fake.node(fake.rootChildren("screen")[0] ?? 0)?.children ?? [];
}

/** Returns the words of the texts at the top of the first root, in the engine's order. */
function texts(): (string | undefined)[] {
    return mountedNodes().map((handle) => fake.node(handle)?.text);
}

/** Returns the tint of the first node of the first root. */
function firstTint(): number[] | undefined {
    return fake.node(mountedNodes()[0] ?? 0)?.tint;
}

/** A text for each name, keyed by it. */
function names(...list: string[]): UiNode {
    return list.map((name) => <text key={name} font={FONT}>{name}</text>);
}

/** Records its effect's runs and cleanups under a name. */
function Tracked(props: { name: string; watch?: unknown; children?: UiNode }): UiNode {
    useEffect(() => {
        calls.push(`${props.name} on`);
        return () => {
            calls.push(`${props.name} off`);
        };
    }, [props.watch]);
    return props.children;
}

/** Throws when told to. */
function Fragile(props: { broken: boolean }): UiNode {
    if (props.broken) {
        throw new Error("broken on purpose");
    }
    return <box />;
}

describe("host elements", () => {
    beforeEach(reset);

    it("builds nodes for nested elements, in order", () => {
        mountUi("screen", (
            <box direction="row" gap={8}>
                <text font={FONT}>Score {3}</text>
                <image width={16} height={16} />
            </box>
        ));
        const [box] = mountedNodes();
        const children = fake.node(box ?? 0)?.children ?? [];
        expect(fake.node(box ?? 0)?.layout).toEqual({ direction: "row", gap: 8 });
        expect(children).toHaveLength(2);
        expect(fake.node(children[0] ?? 0)?.text).toBe("Score 3");
        expect(fake.node(children[1] ?? 0)?.layout).toEqual({ width: 16, height: 16 });
    });

    it("sets only what changed", () => {
        const hud = (fill: ViewColor, width: number, score: number, color: ViewColor) => (
            <box fill={{ ...fill }} radius={4} width={width} padding={{ left: 2 }}>
                <text font={FONT} color={{ ...color }}>{score}</text>
            </box>
        );
        const root = mountUi("screen", hud(RED, 10, 1, RED));
        fake.nodeCalls = [];
        root.update(hud(RED, 10, 1, RED));
        expect(fake.nodeCalls).toEqual([]);
        root.update(hud(BLUE, 10, 1, RED));
        expect(fake.nodeCalls).toEqual(["node_set_tint"]);
        fake.nodeCalls = [];
        root.update(hud(BLUE, 20, 1, RED));
        expect(fake.nodeCalls).toEqual(["node_set_layout"]);
        fake.nodeCalls = [];
        root.update(hud(BLUE, 20, 2, RED));
        expect(fake.nodeCalls).toEqual(["node_set_text"]);
        fake.nodeCalls = [];
        root.update(hud(BLUE, 20, 2, BLUE));
        expect(fake.nodeCalls).toEqual(["node_set_tint"]);
    });

    it("puts a prop back to its default when it goes", () => {
        const root = mountUi("screen", <box opacity={0.5} visible={false} layer={3} fill={RED} />);
        root.update(<box />);
        const node = fake.node(mountedNodes()[0] ?? 0);
        expect(node?.opacity).toBe(1);
        expect(node?.visible).toBe(true);
        expect(node?.layer).toBe(0);
        expect(fake.nodeCalls[fake.nodeCalls.length - 1]).toBe("node_clear_drawable");
    });

    it("draws a border without a fill over nothing", () => {
        mountUi("screen", <box border={2} />);
        expect(firstTint()).toEqual([0, 0, 0, 0]);
    });

    it("writes whole numbers without a fraction, and takes value for children", () => {
        const root = mountUi("screen", <text font={FONT}>{6 / 2}</text>);
        expect(texts()).toEqual(["3"]);
        root.update(<text font={FONT} value={2.5} />);
        expect(texts()).toEqual(["2.5"]);
    });

    it("hands the node to a ref while mounted", () => {
        const ref: UiRef<ViewNode | undefined> = { current: undefined };
        const root = mountUi("screen", <box ref={ref} />);
        expect(ref.current?.handle).toBe(mountedNodes()[0]);
        root.update(<box />);
        expect(ref.current).toBe(undefined);
        root.update(<box ref={ref} />);
        root.unmount();
        expect(ref.current).toBe(undefined);
    });
});

describe("reconciliation", () => {
    beforeEach(reset);

    it("keeps the nodes of keyed children through a reorder", () => {
        const root = mountUi("screen", names("a", "b", "c", "d"));
        const [a, b, c, d] = mountedNodes();
        fake.nodeCalls = [];
        root.update(names("b", "c", "d", "a"));
        expect(mountedNodes()).toEqual([b, c, d, a]);
        expect(fake.nodeCalls).toEqual(["node_set_parent"]);
        root.update(names("d", "c", "b", "a"));
        expect(mountedNodes()).toEqual([d, c, b, a]);
    });

    it("mounts in the middle and destroys what goes", () => {
        const root = mountUi("screen", names("a", "c"));
        const [a, c] = mountedNodes();
        root.update(names("a", "b", "c"));
        expect(texts()).toEqual(["a", "b", "c"]);
        expect(mountedNodes()[0]).toBe(a);
        expect(mountedNodes()[2]).toBe(c);
        root.update(names("c"));
        expect(mountedNodes()).toEqual([c]);
        expect(fake.nodeCount()).toBe(2);
    });

    it("mounts another node when the type changes under a key", () => {
        const root = mountUi("screen", <box key="x" />);
        const [before] = mountedNodes();
        root.update(<image key="x" />);
        expect(mountedNodes()).toHaveLength(1);
        expect(mountedNodes()[0]).not.toBe(before);
    });

    it("keeps an unkeyed component when a sibling of another type comes and goes", () => {
        const view = (open: boolean) => <box>{open && <image />}<Tracked name="kept" /></box>;
        const root = mountUi("screen", view(false));
        root.update(view(true));
        root.update(view(false));
        expect(calls).toEqual(["kept on"]);
    });

    it("keeps order when a component between siblings changes what it returns", () => {
        let show: UiSetState<string[]> = () => undefined;
        function Middle(): UiNode {
            const [list, setList] = useState<string[]>([]);
            show = setList;
            return <>{names(...list)}</>;
        }
        mountUi("screen", <><text font={FONT}>first</text><Middle /><text font={FONT}>last</text></>);
        show(["m1", "m2"]);
        flushUi();
        expect(texts()).toEqual(["first", "m1", "m2", "last"]);
        show(["m2"]);
        flushUi();
        expect(texts()).toEqual(["first", "m2", "last"]);
    });

    it("destroys every node on unmount, once", () => {
        const root = mountUi("screen", <box><Tracked name="inner"><text font={FONT}>a</text></Tracked></box>);
        root.unmount();
        root.unmount();
        expect(root.mounted).toBe(false);
        expect(fake.nodeCount()).toBe(0);
        expect(calls).toEqual(["inner on", "inner off"]);
        expect(() => root.update(<box />)).toThrow("after unmount");
    });

    it("unmounts when the node it is under has gone", () => {
        const parent = createNode("screen");
        const root = mountUi(parent, <Tracked name="a" watch={1}><box /></Tracked>);
        parent.destroy();
        root.update(<box />);
        expect(root.mounted).toBe(false);
        expect(calls).toEqual(["a on", "a off"]);
    });
});

describe("hooks", () => {
    beforeEach(reset);

    it("renders once for several state changes", () => {
        let renders = 0;
        let set: UiSetState<number> = () => undefined;
        function Counter(): UiNode {
            const [count, setCount] = useState(0);
            renders++;
            set = setCount;
            return <text font={FONT}>{count}</text>;
        }
        mountUi("screen", <Counter />);
        for (let call = 0; call < 3; call++) {
            set((current) => current + 1);
        }
        expect(texts()).toEqual(["0"]);
        flushUi();
        expect(texts()).toEqual(["3"]);
        expect(renders).toBe(2);
        set(3);
        flushUi();
        expect(renders).toBe(2);
    });

    it("keeps an undefined state, and makes a first value once", () => {
        let made = 0;
        let set: UiSetState<string | undefined> = () => undefined;
        function Maybe(): UiNode {
            const [name, setName] = useState<string | undefined>(undefined);
            const [size] = useState(() => {
                made++;
                return 7;
            });
            set = setName;
            return <text font={FONT}>{name ?? "none"} {size}</text>;
        }
        mountUi("screen", <Maybe />);
        set("ada");
        flushUi();
        expect(texts()).toEqual(["ada 7"]);
        set(undefined);
        flushUi();
        expect(texts()).toEqual(["none 7"]);
        expect(made).toBe(1);
    });

    it("applies actions through a reducer", () => {
        let send: (action: { add: number }) => void = () => undefined;
        function Total(): UiNode {
            const [total, dispatch] = useReducer((sum: number, action: { add: number }) => sum + action.add, 10);
            send = dispatch;
            return <text font={FONT}>{total}</text>;
        }
        mountUi("screen", <Total />);
        send({ add: 2 });
        send({ add: 3 });
        flushUi();
        expect(texts()).toEqual(["15"]);
    });

    it("runs effects after the commit, children first, and undoes them before the next", () => {
        const view = (watch: number) => (
            <Tracked name="parent" watch={watch}>
                <Tracked name="child" watch={watch} />
            </Tracked>
        );
        const root = mountUi("screen", view(1));
        expect(calls).toEqual(["child on", "parent on"]);
        root.update(view(1));
        expect(calls).toHaveLength(2);
        calls = [];
        root.update(view(2));
        expect(calls).toEqual(["child off", "parent off", "child on", "parent on"]);
        calls = [];
        root.unmount();
        expect(calls).toEqual(["parent off", "child off"]);
    });

    it("compares dependencies past undefined ones", () => {
        function Watcher(props: { first?: number; second?: number }): UiNode {
            useEffect(() => {
                calls.push("ran");
            }, [props.first, props.second]);
            return undefined;
        }
        const root = mountUi("screen", <Watcher second={1} />);
        root.update(<Watcher second={2} />);
        root.update(<Watcher first={1} second={2} />);
        root.update(<Watcher first={1} />);
        expect(calls).toHaveLength(4);
    });

    it("runs an effect without dependencies after every render", () => {
        function Always(props: { count: number }): UiNode {
            useEffect(() => {
                calls.push(`ran ${tostring(props.count)}`);
            });
            return undefined;
        }
        const root = mountUi("screen", <Always count={1} />);
        root.update(<Always count={2} />);
        expect(calls).toEqual(["ran 1", "ran 2"]);
    });

    it("settles state set in an effect before returning, with refs in place", () => {
        function Measured(): UiNode {
            const box = useRef<ViewNode>();
            const [handle, setHandle] = useState(0);
            useEffect(() => {
                setHandle(box.current?.handle ?? -1);
            }, []);
            return <><text font={FONT}>{handle}</text><box ref={box} /></>;
        }
        mountUi("screen", <Measured />);
        expect(texts()[0]).toBe(tostring(mountedNodes()[1]));
    });

    it("recomputes a memo only when a dependency changes", () => {
        function Doubled(props: { value: number; other: number }): UiNode {
            const doubled = useMemo(() => {
                calls.push("computed");
                return props.value * 2;
            }, [props.value]);
            return <text font={FONT}>{doubled}</text>;
        }
        const root = mountUi("screen", <Doubled value={1} other={1} />);
        root.update(<Doubled value={1} other={2} />);
        expect(calls).toHaveLength(1);
        root.update(<Doubled value={4} other={2} />);
        expect(texts()).toEqual(["8"]);
    });

    it("skips a child whose props are the same", () => {
        let renders = 0;
        let bump: UiSetState<number> = () => undefined;
        function Child(props: { name: string; children?: UiNode }): UiNode {
            renders++;
            return <box>{props.name === "" ? undefined : props.children}</box>;
        }
        function Parent(): UiNode {
            const [count, setCount] = useState(0);
            bump = setCount;
            return <><Child name="a" /><text font={FONT}>{count}</text></>;
        }
        const root = mountUi("screen", <Parent />);
        bump(1);
        flushUi();
        expect(renders).toBe(1);
        root.update(<Child name="a" />);
        root.update(<Child name="b" />);
        expect(renders).toBe(3);
    });

    it("refuses hooks outside a render and in another order", () => {
        expect(() => useState(0)).toThrow("useState was called outside a component's render");
        function Shifty(props: { mode: "one" | "two" | "swapped" }): UiNode {
            if (props.mode === "swapped") {
                useRef(0);
            } else {
                useState(0);
            }
            if (props.mode === "two") {
                useState(0);
            }
            return <box />;
        }
        for (const [first, second] of [["one", "two"], ["two", "one"], ["one", "swapped"]] as const) {
            const root = mountUi("screen", <Shifty mode={first} />);
            expect(mountedNodes()).toHaveLength(1);
            root.update(<Shifty mode={second} />);
            expect(fake.nodeCount()).toBe(0);
        }
    });
});

describe("context", () => {
    beforeEach(reset);

    const Tone = createContext("plain");
    const Other = createContext("other");

    /** Shows the tone it reads. */
    function Reader(): UiNode {
        const tone = useContext(Tone);
        calls.push(tone);
        return <text font={FONT}>{tone}</text>;
    }

    /** Never renders again by itself. */
    function Still(): UiNode {
        calls.push("still");
        return <Reader />;
    }

    it("reads the nearest provider, or the default", () => {
        mountUi("screen", (
            <>
                <Reader />
                <Tone.Provider value="outer">
                    <Tone.Provider value="inner"><Other.Provider value="no"><Reader /></Other.Provider></Tone.Provider>
                    <Reader />
                </Tone.Provider>
            </>
        ));
        expect(texts()).toEqual(["plain", "inner", "outer"]);
    });

    it("updates readers under components that do not render again", () => {
        const view = (tone: string) => <Tone.Provider value={tone}><Still /></Tone.Provider>;
        const root = mountUi("screen", view("warm"));
        calls = [];
        root.update(view("cold"));
        expect(texts()).toEqual(["cold"]);
        expect(calls).toEqual(["cold"]);
        root.update(<Tone.Provider value="new" />);
        root.update(<Tone.Provider value="newer" />);
        expect(calls).toEqual(["cold"]);
    });
});

describe("failures", () => {
    beforeEach(reset);

    it("takes down only the root that threw, which an update mounts again", () => {
        const first = mountUi("screen", <><Tracked name="a" /><Fragile broken={false} /></>);
        mountUi("screen", <text font={FONT}>fine</text>);
        first.update(<><Tracked name="a" /><Fragile broken={true} /></>);
        expect(calls).toEqual(["a on", "a off"]);
        expect(texts()).toEqual(["fine"]);
        expect(first.mounted).toBe(true);
        first.update(<Fragile broken={false} />);
        expect(fake.rootChildren("screen")).toHaveLength(2);
        expect(fake.nodeCount()).toBe(4);
    });

    it("renders other roots after one threw in the same flush", () => {
        const setters: UiSetState<boolean>[] = [];
        function Switch(props: { fragile: boolean }): UiNode {
            const [on, setOn] = useState(false);
            setters.push(setOn);
            return props.fragile ? <Fragile broken={on} /> : <text font={FONT}>{on ? "on" : "off"}</text>;
        }
        mountUi("screen", <Switch fragile={true} />);
        mountUi("screen", <Switch fragile={false} />);
        setters.forEach((set) => set(true));
        flushUi();
        expect(texts()).toEqual(["on"]);
    });

    it("runs every cleanup though one throws", () => {
        function Bad(): UiNode {
            useEffect((): UiEffectCleanup => () => {
                throw new Error("cleanup broken on purpose");
            }, []);
            return undefined;
        }
        const root = mountUi("screen", <><Bad /><Tracked name="b" /></>);
        root.unmount();
        expect(calls).toEqual(["b on", "b off"]);
        expect(fake.nodeCount()).toBe(0);
    });

    it("stops state that changes on every render", () => {
        function Endless(): UiNode {
            const [count, setCount] = useState(0);
            useEffect(() => {
                setCount(count + 1);
            });
            return <box />;
        }
        mountUi("screen", <Endless />);
        expect(fake.nodeCount()).toBe(0);
    });

    it("refuses text outside a <text>, repeated keys and elements inside a <text>", () => {
        mountUi("screen", <box>loose</box>);
        mountUi("screen", names("a", "a"));
        mountUi("screen", <text font={FONT}><box /></text>);
        expect(fake.nodeCount()).toBe(0);
    });

    it("unmounts from its own effect once the flush is over", () => {
        const parent = createNode("screen");
        const root = mountUi(parent, <box />);
        function Leaving(): UiNode {
            useEffect(() => {
                root.unmount();
            }, []);
            return <Tracked name="inner" />;
        }
        root.update(<Leaving />);
        expect(calls).toEqual(["inner on", "inner off"]);
        expect(fake.nodeCount()).toBe(1);
    });
});

describe("in a game", () => {
    beforeEach(reset);

    interface TapState {
        taps: number;
    }
    interface TapAction {
        type: "tap";
        count: number;
    }
    const tapGame = defineGame({
        stateVersion: 1,
        initial: (): TapState => ({ taps: 0 }),
        apply: (state: TapState, action: TapAction): { type: "tapped"; taps: number }[] => {
            state.taps += action.count;
            return [{ type: "tapped", taps: state.taps }];
        },
        observe: (state: TapState) => state,
        legalActions: (): TapAction[] => [{ type: "tap", count: 1 }],
        terminal: () => false,
    });

    it("mounts in a scene, renders after a dispatch and a frame, and ends with the scene", () => {
        const table = cogs_native as unknown as Record<string, unknown>;
        const names = ["app_configure", "app_start", "app_carried_state", "clock_play_time"];
        const saved = names.map((name) => table[name] ?? false);
        let runFrame: (batch: cogs_native.FrameBatch) => void = () => undefined;
        table.app_configure = () => undefined;
        table.app_carried_state = () => undefined;
        table.clock_play_time = () => 0;
        table.app_start = (frame: (batch: cogs_native.FrameBatch) => void) => {
            runFrame = frame;
        };
        let setTaps: UiSetState<number> = () => undefined;
        function Taps(): UiNode {
            const [taps, set] = useState(0);
            setTaps = set;
            return <Tracked name="hud"><text font={FONT}>{taps}</text></Tracked>;
        }
        let shown = true;
        const app = startGame({
            id: "taps",
            title: "Taps",
            designSize: { width: 100, height: 100 },
            game: tapGame,
            scenes: [
                defineScene(tapGame, {
                    id: "hud",
                    enter: (ctx) => {
                        ctx.mount(<Taps />);
                    },
                    on: { tapped: (_ctx, event) => setTaps(event.taps) },
                }),
            ],
            controller: () => (shown ? ["hud"] : []),
        });
        const words = () => {
            const container = fake.node(fake.rootChildren("screen")[0] ?? 0)?.children[0];
            return fake.node(fake.node(container ?? 0)?.children[0] ?? 0)?.text;
        };
        const batch: cogs_native.FrameBatch = { ticks: 0, alpha: 0, delta: 0.1, finished: [], finishedCount: 0, events: [], eventCount: 0 };
        const before = words();
        app.dispatch({ type: "tap", count: 1 });
        const dispatched = words();
        setTaps(9);
        runFrame(batch);
        const framed = words();
        shown = false;
        runFrame(batch);
        names.forEach((name, index) => {
            table[name] = saved[index] === false ? undefined : saved[index];
        });
        expect([before, dispatched, framed]).toEqual(["0", "1", "9"]);
        expect(calls).toEqual(["hud on", "hud off"]);
        expect(fake.nodeCount()).toBe(0);
    });
});
