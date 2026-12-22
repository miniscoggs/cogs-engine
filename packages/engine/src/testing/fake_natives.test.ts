import { beforeEach, describe, expect, installFakeNatives, it } from "./index";
import type { FakeNatives } from "./index";

describe("installFakeNatives", () => {
    let fake: FakeNatives;

    beforeEach(() => {
        fake = installFakeNatives();
    });

    it("records what makes a node part of the UI", () => {
        const node = cogs_native.node_create(cogs_native.node_root("screen"));
        cogs_native.node_set_interactive(node, true);
        cogs_native.node_set_inert(node, true);
        cogs_native.node_set_scope(node, true);
        expect(fake.node(node)?.interactive).toBe(true);
        expect(fake.node(node)?.focusable).toBe(false);
        expect(fake.node(node)?.inert).toBe(true);
        expect(fake.node(node)?.scope).toBe(true);
    });

    it("holds the focus of a live focusable node", () => {
        const node = cogs_native.node_create(cogs_native.node_root("screen"));
        expect(cogs_native.ui_focus(node)).toBe(false);
        cogs_native.node_set_focusable(node, true);
        expect(cogs_native.ui_focus(node)).toBe(true);
        expect(cogs_native.ui_focused()).toBe(node);
        cogs_native.node_destroy(node);
        expect(cogs_native.ui_focused()).toBe(0);
    });

    it("records focus moves and answers with the visibility it is given", () => {
        expect(cogs_native.ui_move_focus("down")).toBe(false);
        expect(fake.focusMoves).toEqual(["down"]);
        expect(cogs_native.ui_focus_visible()).toBe(false);
        fake.focusVisible = true;
        expect(cogs_native.ui_focus_visible()).toBe(true);
    });
});
