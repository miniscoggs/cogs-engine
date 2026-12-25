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

    it("stores files as the engine does", () => {
        expect(cogs_native.storage_read("slot.json")).toBe(undefined);
        cogs_native.storage_write("slot.json", "one");
        cogs_native.storage_write("slot.json", "two");
        expect(cogs_native.storage_read("slot.json")).toBe("two");
        expect(cogs_native.storage_read_backup("slot.json")).toBe("one");
        expect(cogs_native.storage_quarantine("slot.json")).toBe(true);
        expect(cogs_native.storage_quarantine("slot.json")).toBe(false);
        expect(fake.files.get("slot.json.corrupt")).toBe("two");
        cogs_native.storage_write("slot.json", "three");
        expect(cogs_native.storage_read_backup("slot.json")).toBe("one");
        cogs_native.storage_remove("slot.json");
        expect(cogs_native.storage_read("slot.json")).toBe(undefined);
        expect(cogs_native.storage_read_backup("slot.json")).toBe(undefined);
        expect(() => cogs_native.storage_write("Slot.json", "")).toThrow("not a storage file name");
        expect(() => cogs_native.storage_write("a/b/slot.json", "")).toThrow("not a storage file name");
    });

    it("lists a folder's files as the engine does", () => {
        for (const name of ["reports/b.json", "reports/a.json", "reports/a.json", "top.json"]) {
            cogs_native.storage_write(name, "text");
        }
        expect(cogs_native.storage_list("reports")).toEqual(["reports/a.json", "reports/b.json"]);
        expect(cogs_native.storage_list("")).toEqual(["top.json"]);
        expect(cogs_native.storage_list("other")).toEqual([]);
    });

    it("hashes text as the engine does", () => {
        expect(cogs_native.storage_checksum("")).toBe("cbf29ce484222325");
        expect(cogs_native.storage_checksum("a")).toBe("af63dc4c8601ec8c");
        expect(cogs_native.storage_checksum("foobar")).toBe("85944171f73967e8");
    });
});
