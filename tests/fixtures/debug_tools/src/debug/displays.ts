// The displays the engine's tests and debug screenshots show: one with every ImGui call scripts have,
// which logs what its controls change, and some that go wrong.

import { log } from "@cogs/engine";
import { defineCommand } from "@cogs/engine/debug/commands";
import { defineDisplay } from "@cogs/engine/debug/displays";
import * as imgui from "@cogs/engine/debug/imgui";

import { session } from "../session";

const values = {
    presses: 0,
    ticked: false,
    slid: 0.25,
    wholeSlid: 3,
    dragged: 1.5,
    wholeDragged: 20,
    typed: 0.125,
    wholeTyped: 7,
    word: "axle",
    side: "left" as "left" | "right",
};

/** Draws the texts and the ways of laying them out. */
function drawText(): void {
    imgui.textColored({ r: 1, g: 0.8, b: 0.2, a: 1 }, "coloured text");
    imgui.sameLine();
    imgui.text("beside plain text, 100% of it");
    imgui.textWrapped("Wrapped text goes on for as long as it needs to and carries on under itself when it reaches the edge of the window.");
    imgui.indent();
    imgui.text("indented");
    imgui.unindent();
    imgui.spacing();
}

/** Draws the controls that hold a value. */
function drawControls(): void {
    values.slid = imgui.sliderNumber("slider", values.slid, 0, 1);
    values.wholeSlid = imgui.sliderNumber("whole slider", values.wholeSlid, 0, 10, { whole: true });
    values.dragged = imgui.dragNumber("drag", values.dragged, { speed: 0.01 });
    values.wholeDragged = imgui.dragNumber("whole drag", values.wholeDragged, { min: 0, max: 100, whole: true });
    values.typed = imgui.inputNumber("number", values.typed);
    values.wholeTyped = imgui.inputNumber("whole number", values.wholeTyped, { step: 1, whole: true });
    values.word = imgui.inputText("text", values.word);
    values.side = imgui.combo("combo", values.side, ["left", "right"]);
    imgui.beginDisabled();
    imgui.button("Disabled");
    imgui.endDisabled();
}

/** Draws the parts still in the box as a table, each with a button that picks it. */
function drawParts(): void {
    if (!imgui.beginTable("parts", 2)) {
        return;
    }
    imgui.tableHeaders(["part", "action"]);
    for (const part of session.app?.state.parts ?? []) {
        imgui.pushId(part);
        imgui.tableNextRow();
        imgui.tableNextColumn();
        imgui.text(part);
        imgui.tableNextColumn();
        if (imgui.smallButton("Pick")) {
            session.app?.dispatch({ type: "pick", part });
        }
        imgui.popId();
    }
    imgui.endTable();
}

defineDisplay({
    name: "widgets",
    title: "Widgets",
    size: { width: 480, height: 680 },
    draw: () => {
        // first, where the smoke run presses them
        if (imgui.button("Press")) {
            values.presses++;
            log(`widgets: pressed ${tostring(values.presses)}`);
        }
        const ticked = imgui.checkbox("tick", values.ticked);
        if (ticked !== values.ticked) {
            values.ticked = ticked;
            log(`widgets: ticked ${tostring(ticked)}`);
        }
        imgui.tooltip("ticks and unticks");
        imgui.separator();
        drawText();
        if (imgui.collapsingHeader("Controls", { open: true })) {
            drawControls();
        }
        if (imgui.collapsingHeader("Structure", { open: true })) {
            if (imgui.treeNode("tree node", { open: true })) {
                imgui.text("inside the node");
                imgui.treePop();
            }
            drawParts();
            imgui.beginChild("area", { height: 60, border: true });
            imgui.text("an area of its own");
            imgui.endChild();
        }
        imgui.plotLines("graph", [0, 1, 4, 9, 16, 9, 4, 1, 0], { min: 0 });
    },
});

defineDisplay({
    name: "broken",
    title: "Broken",
    draw: () => {
        imgui.pushId("outer");
        imgui.beginChild("area");
        if (imgui.beginTable("parts", 2)) {
            imgui.tableNextColumn();
        }
        imgui.beginDisabled();
        throw new Error("a display broken on purpose");
    },
});

defineCommand({
    name: "values",
    help: "prints what the widgets display holds",
    tier: "display",
    run: (_args, out) => {
        const { presses, ticked, slid, wholeSlid, word } = values;
        out([presses, ticked, slid, wholeSlid, word].map((value) => tostring(value)).join(" "));
    },
});

defineCommand({
    name: "text_in_update",
    help: "calls ImGui from the scene's update, once",
    tier: "display",
    run: () => {
        session.inUpdate = () => {
            session.inUpdate = undefined;
            imgui.text("nowhere to go");
        };
    },
});
