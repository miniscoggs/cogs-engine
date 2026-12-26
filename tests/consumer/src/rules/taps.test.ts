import { GameHost } from "@cogs/engine";
import { describe, expect, it } from "@cogs/engine/testing";

import { tapGame } from "./taps";

describe("taps", () => {
    it("counts each tap", () => {
        const host = new GameHost(tapGame, 1);
        host.dispatch({ type: "tap" }, 0);
        host.dispatch({ type: "tap" }, 0);
        expect(host.state).toEqual({ taps: 2 });
    });
});
