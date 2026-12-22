import { describe, expect, it } from "../testing";
import { Fragment, h } from "./index";
import type { UiChild, UiElement, UiNode } from "./index";

const FONT = 1 as cogs_native.FontHandle;

/** Returns each child's text: a string or number itself, an element's key or tag. */
function labels(children: UiChild[]): (string | number)[] {
    return children.map((child) => {
        if (typeof child !== "object") {
            return child;
        }
        return child.key ?? (child.type as string);
    });
}

/** A component that passes its own children on. */
function Panel(props: { title?: string; children?: UiNode }): UiElement {
    return <box>{props.children}</box>;
}

describe("jsx", () => {
    it("keeps the tag and its props, taking key out", () => {
        const element = <box key="hud" />;
        expect(element.type).toBe("box");
        expect(element.key).toBe("hud");
        expect(element.props).toEqual({ children: [] });
    });

    it("hands a component its props without calling it", () => {
        const element = <Panel title="Pause">Resume</Panel>;
        expect(element.type).toBe(Panel);
        expect(element.props.title).toBe("Pause");
        expect(element.props.children).toEqual(["Resume"]);
    });

    it("counts children past holes", () => {
        const missing: UiNode = undefined;
        const element = <box>{missing}<text font={FONT}>a</text>{missing}<image />{missing}</box>;
        expect(labels(element.props.children)).toEqual(["text", "image"]);
    });

    it("drops the children of false and true conditions", () => {
        const shown: boolean = true;
        const hidden: boolean = false;
        const element = <box>{hidden && <image />}{shown && <text font={FONT} />}{shown}{hidden}</box>;
        expect(labels(element.props.children)).toEqual(["text"]);
    });

    it("keeps numbers, zero and empty strings", () => {
        const element = <text font={FONT}>Score: {0}{""}</text>;
        expect(element.props.children).toEqual(["Score: ", 0, ""]);
    });

    it("flattens a mapped list and keeps its keys", () => {
        const names = ["ada", "bo"];
        const element = (
            <box>
                <text font={FONT} key="title" />
                {names.map((name) => <text font={FONT} key={name}>{name}</text>)}
            </box>
        );
        expect(labels(element.props.children)).toEqual(["title", "ada", "bo"]);
    });

    it("flattens a mapped list with holes, even at its start", () => {
        const element = (
            <box>
                {[1, 2, 3, 4].map((id) => (id % 2 === 0 ? <text font={FONT} key={id} /> : undefined))}
            </box>
        );
        expect(labels(element.props.children)).toEqual([2, 4]);
    });

    it("passes a component's missing children on as none", () => {
        const element = Panel({});
        expect(element.props.children).toEqual([]);
    });

    it("takes children from props when the tag has none", () => {
        const element = <Panel children={["a", "b"]} />;
        expect(element.props.children).toEqual(["a", "b"]);
    });

    it("builds a fragment that returns its children", () => {
        const element = (
            <>
                <text font={FONT} />
                {false}
                <image />
            </>
        );
        expect(element.type).toBe(Fragment);
        expect(labels(Fragment(element.props) as UiChild[])).toEqual(["text", "image"]);
    });
});
