// the testing library first: it fakes the natives that timeline.ts needs as it loads
import { describe, expect, fakeConsole, fakeDisplays, installFakeNatives, it } from "../../testing";
import type { FakeNatives } from "../../testing";

import { appHooks } from "../../app/hooks";
import { startGame } from "../../app/start";
import { serialisePlain } from "../../game/plain_text";
import { defineGame } from "../../rules";
import { configureTimeline } from "./timeline";

// taken as they load, since other tests empty the hooks
const started = [...appHooks.started];

interface PileState {
    /** Every number added, which going back wrongly would leave a trace in. */
    added: number[];
    total: number;
}
type PileAction = { type: "add"; amount: number };

const pileGame = defineGame({
    stateVersion: 1,
    initial: (seed: number): PileState => ({ added: [], total: seed }),
    apply: (state: PileState, { amount }: PileAction) => {
        state.added.push(amount);
        state.total = state.total * 2 + amount;
        return [{ type: "added" }];
    },
    observe: (state: PileState) => state,
    legalActions: () => [],
    terminal: () => false,
});

const walkGame = defineGame({
    stateVersion: 1,
    tickRate: 10,
    initial: () => ({ place: 1 }),
    apply: (state: { place: number }, action: PileAction | { type: "tick" }): never[] => {
        state.place = (state.place * 3 + (action.type === "tick" ? 1 : action.amount)) % 1009;
        return [];
    },
    observe: (state: { place: number }) => state,
    legalActions: () => [],
    terminal: () => false,
});

/**
 * Starts a game with the hooks debug code set, and stops faking when the test's work is done.
 *
 * @param start - Starts it.
 * @param work - The test.
 */
function withApp<App>(start: () => App, work: (app: App, fake: FakeNatives) => void): void {
    const fake = installFakeNatives();
    appHooks.started.length = 0;
    appHooks.started.push(...started);
    appHooks.drive = undefined;
    appHooks.inputOpen = undefined;
    const app = start();
    appHooks.started.length = 0;
    work(app, fake);
    appHooks.inputOpen = undefined;
    fake.restore();
}

const app = { id: "timeline-test", title: "Timeline", designSize: { width: 100, height: 100 }, seed: 1 };
const startPile = () => startGame({ ...app, game: pileGame });
const startWalk = () => startGame({ ...app, game: walkGame });

/**
 * Plays the turn-based game for five actions and returns its state after each number of them.
 *
 * @param game - The game.
 */
function playPile(game: ReturnType<typeof startPile>): string[] {
    const states = [serialisePlain(game.state)];
    for (const amount of [3, 1, 4, 1, 5]) {
        game.dispatch({ type: "add", amount });
        states.push(serialisePlain(game.state));
    }
    return states;
}

describe("the timeline of a turn-based game", () => {
    it("goes to the state after each action, and forward to live again", () => {
        withApp(startPile, (game, fake) => {
            const states = playPile(game);
            const live = serialisePlain(game.host.save());
            for (const position of [2, 0, 4, 1, 3]) {
                fakeDisplays.set("timeline", "action", position);
                expect(serialisePlain(game.state)).toBe(states[position]);
                expect(game.host.log).toHaveLength(position);
            }
            expect(fake.paused.has("debug")).toBe(true);
            fakeDisplays.press("timeline", "Step back");
            expect(serialisePlain(game.state)).toBe(states[2]);
            fakeDisplays.press("timeline", "Step forward");
            expect(serialisePlain(game.state)).toBe(states[3]);
            fakeDisplays.press("timeline", "Back to live");
            expect(serialisePlain(game.host.save())).toBe(live);
            expect(fake.paused.has("debug")).toBe(true);
        });
    });

    it("plays on from the point chosen, with nothing later in the log", () => {
        withApp(startPile, (game, fake) => {
            const states = playPile(game);
            fakeDisplays.set("timeline", "action", 2);
            fakeDisplays.press("timeline", "Resume from here");
            expect(fake.paused.has("debug")).toBe(false);
            expect(game.host.log.map(({ action }) => action.amount)).toEqual([3, 1]);
            game.dispatch({ type: "add", amount: 9 });
            const branched = serialisePlain(game.state);
            game.dispatch({ type: "add", amount: 9 });
            fakeDisplays.set("timeline", "action", 3);
            expect(serialisePlain(game.state)).toBe(branched); // not the state the dropped action led to
            fakeDisplays.set("timeline", "action", 2);
            expect(serialisePlain(game.state)).toBe(states[2]);
        });
    });

    it("rewinds by when the actions were dispatched", () => {
        withApp(startPile, (game) => {
            const readTime = cogs_native.clock_play_time;
            let playTime = 0;
            cogs_native.clock_play_time = () => playTime;
            for (const amount of [3, 1, 4]) {
                playTime += 2;
                game.dispatch({ type: "add", amount });
            }
            playTime = 7;
            expect(fakeConsole.run("rewind 2")).toEqual(["paused at action 2, 1 behind live"]);
            expect(fakeConsole.run("rewind 2")).toEqual(["paused at action 1, 2 behind live"]);
            expect(fakeConsole.run("rewind 99")).toEqual(["paused at action 0, 3 behind live"]);
            cogs_native.clock_play_time = readTime;
        });
    });
});

describe("the timeline of a real-time game", () => {
    /**
     * Plays for a number of ticks, with an action before every fourth, and returns the state at each.
     *
     * @param game - The game.
     * @param fake - The natives it runs on.
     * @param ticks - How many.
     */
    const walk = (game: ReturnType<typeof startWalk>, fake: FakeNatives, ticks: number): number[] => {
        const places = [game.state.place];
        for (let tick = 0; tick < ticks; tick++) {
            fake.runFrame({ ticks: 1 });
            if (tick % 4 === 0) {
                game.dispatch({ type: "add", amount: tick });
            }
            places.push(game.state.place);
        }
        return places;
    };

    it("goes to the state at each tick, that tick's actions included", () => {
        withApp(startWalk, (game, fake) => {
            const places = walk(game, fake, 35);
            for (const position of [29, 30, 5, 0, 21]) {
                fakeDisplays.set("timeline", "tick", position);
                expect([game.host.ticks, game.state.place]).toEqual([position, places[position]]);
            }
            fakeDisplays.set("timeline", "tick", 35);
            expect(game.state.place).toBe(places[35]);
        });
    });

    it("rewinds by seconds, says where it is, and refuses what is not a time", () => {
        withApp(startWalk, (game, fake) => {
            walk(game, fake, 35);
            expect(fakeConsole.run("rewind 0")).toEqual(["rewind: <seconds> must be more than 0"]);
            expect(fake.paused.has("debug")).toBe(false);
            expect(fakeConsole.run("rewind 1.5")).toEqual(["paused at tick 20, 15 (1.5 s) behind live"]);
            expect(fakeDisplays.draw("timeline")[1]?.label).toBe("tick 20, 15 (1.5 s) behind live");
        });
    });

    it("makes the point live when the game is run on from it", () => {
        withApp(startWalk, (game, fake) => {
            const places = walk(game, fake, 35);
            fakeConsole.run("rewind 2");
            fake.runFrame({ ticks: 1 }); // as the step command has it
            expect(game.host.ticks).toBe(16);
            expect(fakeDisplays.draw("timeline")[1]?.label).toBe("tick 16, live");
            expect(game.host.log.every(({ tick }) => (tick ?? 0) <= 15)).toBe(true);
            fakeDisplays.set("timeline", "tick", 12);
            expect(game.state.place).toBe(places[12]);
        });
    });

    it("keeps the player's input out only while it holds the game in the past", () => {
        withApp(startWalk, (game, fake) => {
            walk(game, fake, 35);
            fakeConsole.run("rewind 1");
            expect(appHooks.inputOpen?.()).toBe(false);
            fake.paused.delete("debug"); // as the resume command does
            expect(appHooks.inputOpen?.()).toBe(true);
            fakeConsole.run("rewind 1");
            fakeDisplays.press("timeline", "Back to live");
            expect(appHooks.inputOpen === undefined).toBe(true);
        });
    });

    it("follows a game that a recovery rolled back", () => {
        withApp(startWalk, (game, fake) => {
            const places = walk(game, fake, 35);
            game.host.rollBack(); // to tick 30
            fakeDisplays.set("timeline", "tick", 25);
            fakeDisplays.press("timeline", "Back to live");
            expect([game.host.ticks, game.state.place]).toEqual([30, places[30]]);
        });
    });

    it("keeps as many snapshots as it is told to, as far apart", () => {
        configureTimeline({ interval: 5, depth: 3 });
        withApp(startWalk, (game, fake) => {
            const places = walk(game, fake, 33);
            expect(fakeConsole.run("rewind 99")).toEqual(["paused at tick 20, 13 (1.3 s) behind live"]);
            expect(game.state.place).toBe(places[20]);
        });
        configureTimeline({ interval: 10, depth: 120 }); // the default of this game
        expect(() => {
            configureTimeline({ depth: 0 });
        }).toThrow("whole numbers from 1");
    });

    it("leaves a replay that is playing alone", () => {
        withApp(startWalk, (game, fake) => {
            walk(game, fake, 35);
            appHooks.drive = () => undefined;
            expect(fakeConsole.run("rewind 1")).toEqual(["rewind: a replay is playing: wait for its end"]);
            expect(fakeDisplays.draw("timeline")).toHaveLength(1);
            appHooks.drive = undefined;
            expect(game.host.ticks).toBe(35);
        });
    });
});
