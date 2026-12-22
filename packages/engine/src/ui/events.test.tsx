import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import type { ViewNode } from "../view";
import { checkFocusVisibility } from "./behaviours";
import { h, mountUi, useDraggable, useFocusable, usePressable, useRef } from "./index";
import type { UiDraggable, UiFocusable, UiNode, UiPressable, UiRef } from "./index";
import { flushUi } from "./root";

let fake: FakeNatives;
let calls: string[] = [];

/** Starts a test afresh; each describe registers it, as a hook outside one runs for every file's tests. */
function reset(): void {
    fake = installFakeNatives();
    calls = [];
}

/** Returns the handle a ref holds, 0 when empty. */
function handleOf(ref: UiRef<ViewNode | undefined>): number {
    return ref.current?.handle ?? 0;
}

/** Makes a ref outside a component. */
function makeRef(): UiRef<ViewNode | undefined> {
    return { current: undefined };
}

/** Returns a handler that records its name and says whether it dealt with the event. */
function note(name: string, handled?: boolean) {
    return (): boolean | undefined => {
        calls.push(name);
        return handled;
    };
}

describe("ui events", () => {
    beforeEach(reset);

    it("bubble through components to the elements around until one is handled", () => {
        const inner = makeRef();
        const Middle = (props: { children?: UiNode }): UiNode => props.children;
        mountUi("screen", (
            <box onClick={note("outer")}>
                <box onClick={note("middle", true)} onPress={note("press middle")}>
                    <Middle><box ref={inner} interactive onClick={note("inner")} /></Middle>
                </box>
            </box>
        ));
        fake.fireUi(handleOf(inner), "uiClick");
        expect(calls).toEqual(["inner", "middle"]);
        calls = [];
        fake.fireUi(handleOf(inner), "uiPress");
        expect(calls).toEqual(["press middle"]);
    });

    it("carry the node, pointer and position", () => {
        const button = makeRef();
        let seen = "";
        mountUi("screen", (
            <box onPress={(event) => {
                seen = `${tostring(event.node.handle === handleOf(button))} ${event.id} ${tostring(event.touch)} ${event.x},${event.y}`;
            }}>
                <box ref={button} interactive />
            </box>
        ));
        fake.fireUi(handleOf(button), "uiPress", { id: 2, touch: true, x: 5, y: 6 });
        expect(seen).toBe("true 2 true 5,6");
    });

    it("keep a press outside a scope from the elements around it", () => {
        const dialog = makeRef();
        mountUi("screen", <box onOutside={note("outer")}><box ref={dialog} scope onOutside={note("dialog")} /></box>);
        fake.fireUi(handleOf(dialog), "uiOutside");
        expect(calls).toEqual(["dialog"]);
    });

    it("stop at a handler that throws, and drop events for elements that are gone", () => {
        const button = makeRef();
        const broken = (): void => {
            throw new Error("handler broken on purpose");
        };
        const root = mountUi("screen", <box onClick={note("outer")}><box ref={button} onClick={broken} /></box>);
        const handle = handleOf(button);
        fake.fireUi(handle, "uiClick");
        root.unmount();
        fake.fireUi(handle, "uiClick");
        expect(calls).toEqual([]);
    });

    it("set the input flags on nodes, and clear them", () => {
        const target = makeRef();
        const root = mountUi("screen", <box ref={target} interactive focusable scope inert />);
        const node = fake.node(handleOf(target));
        expect([node?.interactive, node?.focusable, node?.scope, node?.inert]).toEqual([true, true, true, true]);
        root.update(<box ref={target} />);
        expect([node?.interactive, node?.focusable, node?.scope, node?.inert]).toEqual([false, false, false, false]);
    });

    it("move the focus for a direction no handler consumes", () => {
        const slider = makeRef();
        const button = makeRef();
        mountUi("screen", (
            <box onNav={note("panel")}>
                <box ref={slider} focusable onNav={(event) => event.direction === "left" || event.direction === "right"} />
                <box ref={button} focusable />
            </box>
        ));
        fake.fireUi(handleOf(slider), "uiNav", { direction: "left" });
        expect(fake.focusMoves).toEqual([]);
        fake.fireUi(handleOf(slider), "uiNav", { direction: "down" });
        fake.fireUi(handleOf(button), "uiNav", { direction: "right" });
        expect(fake.focusMoves).toEqual(["down", "right"]);
        expect(calls).toEqual(["panel", "panel"]);
    });

    it("click the focused element for a confirm no handler consumes", () => {
        const plain = makeRef();
        const own = makeRef();
        const unfocusable = makeRef();
        mountUi("screen", (
            <box>
                <box ref={plain} focusable onClick={note("click")} />
                <box ref={own} focusable onClick={note("no")} onConfirm={note("confirm", true)} />
                <box ref={unfocusable} onClick={note("no")} />
            </box>
        ));
        for (const ref of [plain, own, unfocusable]) {
            fake.fireUi(handleOf(ref), "uiConfirm");
        }
        expect(calls).toEqual(["click", "confirm"]);
    });
});

describe("ui behaviours", () => {
    beforeEach(reset);

    it("track hover and press, and click unless disabled", () => {
        const button = makeRef();
        let state: UiPressable | undefined;
        function Button(props: { disabled: boolean }): UiNode {
            state = usePressable({ disabled: props.disabled, onClick: note("click") });
            return <box ref={button} {...state.props} />;
        }
        const seen = () => [state?.hovered, state?.pressed];
        const root = mountUi("screen", <box onClick={note("outer")}><Button disabled={false} /></box>);
        const handle = handleOf(button);
        fake.fireUi(handle, "uiEnter");
        fake.fireUi(handle, "uiPress");
        expect(seen()).toEqual([true, true]);
        fake.fireUi(handle, "uiRelease", { id: 3 }); // another finger
        expect(seen()).toEqual([true, true]);
        fake.fireUi(handle, "uiRelease");
        fake.fireUi(handle, "uiClick");
        fake.fireUi(handle, "uiLeave");
        expect(seen()).toEqual([false, false]);
        root.update(<box onClick={note("outer")}><Button disabled={true} /></box>);
        fake.fireUi(handle, "uiPress");
        fake.fireUi(handle, "uiClick");
        expect(seen()).toEqual([false, false]);
        expect(calls).toEqual(["click"]);
    });

    it("track the focus, and show it only while keys or a controller are in use", () => {
        const button = makeRef();
        let state: UiFocusable | undefined;
        let renders = 0;
        function Button(): UiNode {
            state = useFocusable();
            renders++;
            return <box ref={button} {...state.props} />;
        }
        const seen = () => [state?.focused, state?.focusVisible];
        mountUi("screen", <Button />);
        fake.focusVisible = true;
        checkFocusVisibility();
        flushUi();
        expect(renders).toBe(1);
        fake.fireUi(handleOf(button), "uiFocus");
        expect(seen()).toEqual([true, true]);
        fake.focusVisible = false;
        checkFocusVisibility();
        flushUi();
        expect(seen()).toEqual([true, false]);
        fake.fireUi(handleOf(button), "uiBlur");
        expect(seen()).toEqual([false, false]);
    });

    it("follow one pointer's drag", () => {
        const knob = makeRef();
        let state: UiDraggable | undefined;
        function Knob(): UiNode {
            const from = useRef(0);
            state = useDraggable({
                onDragStart: (event) => {
                    from.current = event.x;
                },
                onDrag: (event, offset) => calls.push(`${from.current}: ${event.x} ${offset.x},${offset.y}`),
                onDragEnd: (_event, offset) => calls.push(`end ${offset.x}`),
            });
            return <box ref={knob} {...state.props} />;
        }
        mountUi("screen", <Knob />);
        const handle = handleOf(knob);
        fake.fireUi(handle, "uiDrag", { x: 1 }); // started before it mounted
        fake.fireUi(handle, "uiDragStart", { x: 10, y: 10 });
        fake.fireUi(handle, "uiDragStart", { id: 1, x: 90 });
        expect(state?.dragging).toBe(true);
        fake.fireUi(handle, "uiDrag", { x: 14, y: 9 });
        fake.fireUi(handle, "uiDrag", { id: 1, x: 95 });
        fake.fireUi(handle, "uiDragEnd", { id: 1, x: 95 });
        fake.fireUi(handle, "uiDragEnd", { x: 20, y: 10 });
        expect(state?.dragging).toBe(false);
        expect(calls).toEqual(["10: 14 4,-1", "end 10"]);
    });
});
