// the testing library first: it fakes the natives that displays.ts and imgui.ts need as they load
import { describe, expect, fakeDisplays, it } from "../testing";

import { defineDisplay } from "./displays";
import * as imgui from "./imgui";

describe("defineDisplay", () => {
    it("adds a display by name, drawn only when asked for", () => {
        let draws = 0;
        defineDisplay({
            name: "lines",
            title: "Lines",
            size: { width: 200, height: 100 },
            draw: () => {
                draws++;
                imgui.text("one");
                imgui.textColored({ r: 1, g: 0, b: 0, a: 1 }, "two");
                imgui.textWrapped("three");
            },
        });
        expect(fakeDisplays.displays.get("lines")?.title).toBe("Lines");
        expect(draws).toBe(0);
        const items = fakeDisplays.draw("lines");
        expect(items.map(({ call, label }) => `${call} ${label}`)).toEqual(["text one", "textColored two", "textWrapped three"]);
        expect(draws).toBe(1);
    });

    it("refuses a name that is taken", () => {
        defineDisplay({ name: "once", title: "First", draw: () => undefined });
        expect(() => {
            defineDisplay({ name: "once", title: "Second", draw: () => undefined });
        }).toThrow("already one of that name");
        expect(fakeDisplays.displays.get("once")?.title).toBe("First");
    });
});

describe("the recording fake", () => {
    it("presses a button and sets each control by its label", () => {
        let presses = 0;
        const values = { ticked: false, slid: 1, dragged: 2, typed: 3, word: "a", side: "left" as "left" | "right" };
        defineDisplay({
            name: "controls",
            title: "Controls",
            draw: () => {
                presses += imgui.button("Press") ? 1 : 0;
                presses += imgui.smallButton("Small") ? 10 : 0;
                values.ticked = imgui.checkbox("Ticked", values.ticked);
                values.slid = imgui.sliderNumber("Slid", values.slid, 0, 10, { whole: true });
                values.dragged = imgui.dragNumber("Dragged", values.dragged, { speed: 0.1, min: 0 });
                values.typed = imgui.inputNumber("Typed", values.typed, { step: 1 });
                values.word = imgui.inputText("Word", values.word);
                values.side = imgui.combo("Side", values.side, ["left", "right"]);
            },
        });
        fakeDisplays.draw("controls");
        expect(presses).toBe(0);
        fakeDisplays.press("controls", "Press");
        fakeDisplays.press("controls", "Small");
        expect(presses).toBe(11);
        fakeDisplays.set("controls", "Ticked", true);
        fakeDisplays.set("controls", "Slid", 5);
        fakeDisplays.set("controls", "Dragged", 2.5);
        fakeDisplays.set("controls", "Typed", 7);
        fakeDisplays.set("controls", "Word", "b");
        fakeDisplays.set("controls", "Side", "right");
        expect(values).toEqual({ ticked: true, slid: 5, dragged: 2.5, typed: 7, word: "b", side: "right" });
        expect(() => fakeDisplays.set("controls", "Side", "up")).toThrow("not a choice");
        expect(() => fakeDisplays.set("controls", "Ticked", 1)).toThrow("takes a boolean, not a number");
        expect(() => fakeDisplays.press("controls", "Nothing")).toThrow("0 controls called 'Nothing'");
    });

    it("tells controls with one label apart by the ids around them", () => {
        const pressed: string[] = [];
        defineDisplay({
            name: "rows",
            title: "Rows",
            draw: () => {
                if (imgui.beginTable("parts", 2)) {
                    imgui.tableHeaders(["part", ""]);
                    for (const part of ["axle", "bolt"]) {
                        imgui.pushId(part);
                        imgui.tableNextRow();
                        imgui.tableNextColumn();
                        imgui.text(part);
                        imgui.tableNextColumn();
                        imgui.beginDisabled(part === "axle");
                        if (imgui.smallButton("Take")) {
                            pressed.push(part);
                        }
                        imgui.endDisabled();
                        imgui.popId();
                    }
                    imgui.endTable();
                }
            },
        });
        const items = fakeDisplays.press("rows", "bolt/Take");
        expect(pressed).toEqual(["bolt"]);
        const buttons = items.filter(({ call }) => call === "smallButton");
        expect(buttons.map(({ path, disabled }) => [path, disabled])).toEqual([
            ["axle/Take", true],
            ["bolt/Take", false],
        ]);
        expect(() => fakeDisplays.press("rows", "axle/Take")).toThrow("is disabled");
        expect(() => fakeDisplays.press("rows", "Take")).toThrow("disabled");
    });

    it("opens nodes, headers and areas, and keeps a graph's numbers", () => {
        defineDisplay({
            name: "nested",
            title: "Nested",
            draw: () => {
                if (imgui.collapsingHeader("Header", { open: true }) && imgui.treeNode("Node")) {
                    imgui.beginChild("area", { height: 50, border: true });
                    imgui.indent();
                    imgui.text("deep");
                    imgui.tooltip("a hint");
                    imgui.unindent();
                    imgui.endChild();
                    imgui.treePop();
                }
                imgui.separator();
                imgui.sameLine();
                imgui.spacing();
                imgui.plotLines("graph", [1, 2, 3], { min: 0 });
            },
        });
        const items = fakeDisplays.draw("nested");
        expect(items.map(({ path }) => path)).toEqual(["Header", "Node", "Node/deep", "Node/a hint", "graph"]);
        expect(items[4]?.value).toEqual([1, 2, 3]);
    });

    it("throws for what the engine makes a script error", () => {
        expect(() => {
            imgui.text("nowhere");
        }).toThrow("only from a display's draw");
        let mistake = (): void => undefined;
        defineDisplay({
            name: "mistaken",
            title: "Mistaken",
            draw: () => {
                mistake();
            },
        });
        const failsWith = (message: string, draw: () => void): void => {
            mistake = draw;
            expect(() => fakeDisplays.draw("mistaken")).toThrow(message);
        };
        failsWith("nothing to close", () => {
            imgui.popId();
        });
        failsWith("popId must come first", () => {
            imgui.indent();
            imgui.pushId(1);
            imgui.unindent();
        });
        failsWith("without endDisabled", () => {
            imgui.beginDisabled();
        });
        failsWith("not inside a beginTable", () => {
            imgui.tableNextRow();
        });
        failsWith("2 names for 1 columns", () => {
            imgui.beginTable("narrow", 1);
            imgui.tableHeaders(["a", "b"]);
        });
        failsWith("must not be empty", () => {
            imgui.button("");
        });
        // and a draw that threw leaves none under way
        expect(() => {
            imgui.text("nowhere");
        }).toThrow("only from a display's draw");
    });
});
