import { GameHost } from "@cogs/engine";
import { describe, expect, it } from "@cogs/engine/testing";

import { tapGame } from "./taps";

describe("taps", () => {
    it("starts at none", () => {
        expect(tapGame.initial(1)).toEqual({ taps: 0 });
    });

    it("counts each tap", () => {
        const host = new GameHost(tapGame, 1); // 1 is the random seed, which these rules do not use
        host.dispatch({ type: "tap" }, 0);
        host.dispatch({ type: "tap" }, 0);
        expect(host.state).toEqual({ taps: 2 });
    });
});
