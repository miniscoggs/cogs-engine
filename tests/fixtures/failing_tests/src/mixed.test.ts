// Run by CTest, which expects this bundle to fail: two tests fail and the rest must still run.

import { describe, expect, it } from "@cogs/engine/testing";

describe("mixed", () => {
    it("fails a check", () => {
        expect({ score: 1 }).toEqual({ score: 2 });
    });

    it("passes after a failure", () => {
        expect(1).toBe(1);
    });

    it("fails by throwing", () => {
        throw new Error("thrown on purpose");
    });
});

it("passes at the top level", () => {
    expect("cogs").toHaveLength(4);
});
