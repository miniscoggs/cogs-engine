// the testing library first: it fakes the natives that the timeline needs as it loads
import { describe, expect, fakeConsole, fakeDisplays, installFakeNatives, it } from "@cogs/engine/testing";

import { serialisePlain, startGame } from "@cogs/engine";
import "@cogs/engine/debug/tools/timeline";

import { cogCatcherGame } from "../rules/cog_catcher";

const TICKS = 200;

describe("Cog Catcher's timeline", () => {
    it("goes to the state play had at each tick, back to live, and plays on from the past", () => {
        const fake = installFakeNatives();
        const app = startGame({
            id: "timeline-test",
            title: "Timeline",
            designSize: { width: 1280, height: 720 },
            game: cogCatcherGame,
            seed: 5,
        });
        const states = [serialisePlain(app.state)];
        for (let tick = 1; tick <= TICKS; tick++) {
            fake.runFrame({ ticks: 1 });
            if (tick % 9 === 0) {
                app.dispatch({ type: "moveTo", lane: tick % 5 });
            }
            states.push(serialisePlain(app.state));
        }
        const live = serialisePlain(app.host.save());
        for (const tick of [150, 31, 90, 199, 0, 117]) {
            fakeDisplays.set("timeline", "tick", tick);
            expect(serialisePlain(app.state)).toBe(states[tick]);
        }
        fakeDisplays.press("timeline", "Back to live");
        expect(serialisePlain(app.host.save())).toBe(live);

        expect(fakeConsole.run("rewind 2")).toEqual(["paused at tick 140, 60 (2.0 s) behind live"]);
        fakeDisplays.press("timeline", "Resume from here");
        expect(app.host.toReplay().ticks).toBe(140);
        expect(app.host.log.every(({ tick }) => (tick ?? 0) <= 140)).toBe(true);
        expect(fake.paused.has("debug")).toBe(false);
        fake.restore();
    });
});
