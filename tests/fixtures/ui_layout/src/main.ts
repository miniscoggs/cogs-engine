// The layout fixture: a red panel in the middle of the window, holding a green and a blue box that
// share its inside. Needs the ui module.

import { createNode, startGame } from "@cogs/engine";
import type { ViewColor, ViewLayoutStyle, ViewNode } from "@cogs/engine";
import { defineGame } from "@cogs/engine/rules";

const idleGame = defineGame({
    stateVersion: 1,
    initial: () => ({ moves: 0 }),
    apply: (state: { moves: number }, action: { type: "move" }): never[] => {
        state.moves += action.type === "move" ? 1 : 0;
        return [];
    },
    observe: (state: { moves: number }) => state,
    legalActions: () => [{ type: "move" as const }],
    terminal: () => false,
});

const PANEL: ViewLayoutStyle = { anchor: "centre", width: 40, height: 40, padding: 4, gap: 4, direction: "row" };

let panel: ViewNode | undefined;
const shares: ViewNode[] = [];

/**
 * Adds a box that takes its share of the panel.
 *
 * @param parent - The panel.
 * @param fill - Its colour.
 */
function addShare(parent: ViewNode, fill: ViewColor): void {
    const share = createNode(parent);
    share.setLayout({ width: "grow", height: "100%" });
    share.setBox({ fill });
    shares.push(share);
}

startGame({
    id: "ui-layout-fixture",
    title: "Layout fixture",
    designSize: { width: 64, height: 64 },
    game: idleGame,
    seed: 1,
    start: () => {
        panel = createNode("screen");
        panel.setLayout(PANEL);
        panel.setBox({ fill: { r: 1, g: 0, b: 0, a: 1 } });
        addShare(panel, { r: 0, g: 1, b: 0, a: 1 });
        addShare(panel, { r: 0, g: 0, b: 1, a: 1 });
    },
});

/** Moves the panel to the window's bottom right corner. */
function moveToCorner(): void {
    panel?.setLayout({ ...PANEL, anchor: "bottomRight" });
}

/** Stops laying everything out, then puts the panel at the top left by hand. */
function release(): void {
    for (const share of shares) {
        share.setLayout(undefined);
    }
    panel?.setLayout(undefined);
    if (panel !== undefined) {
        panel.position = { x: 0, y: 0 };
    }
}

export { moveToCorner, release };
