// Going back to an earlier point of the running game: the `rewind` command and the `timeline` window.
// A position is a number of ticks, or of actions in a turn-based game. Imported by a game's debug entry.

import { appHooks } from "../../app/hooks";
import type { AppHooksGame } from "../../app/hooks";
import type { GameHostSaved } from "../../game/host";
import { savedAt } from "../../game/rebuild";
import type { GameSnapshot } from "../../game/rebuild";
import type { GameAction } from "../../rules";
import { defineCommand } from "../commands";
import { defineDisplay } from "../displays";
import * as imgui from "../imgui";
import requireLibrary from "../require_library";

requireLibrary("tools/timeline", "tools", "tools_linked");

interface TimelineOptions {
    /** Ticks between snapshots, or actions in a turn-based game; one second's worth, or 1, by default. */
    interval?: number;
    /** How many snapshots are kept, which is how far back it goes; 120 by default. */
    depth?: number;
}

interface Timeline {
    app: AppHooksGame;
    /** Oldest first, and never empty; past the game's position too while it is away from live play. */
    snapshots: GameSnapshot<unknown>[];
    /** Live play as it was left, while the game is at an earlier point. */
    live?: GameHostSaved<unknown, GameAction>;
}

let interval: number | undefined;
let depth = 120;
let timeline: Timeline | undefined;

/**
 * Changes how often the timeline takes a snapshot and how many it keeps. Going to a point runs the
 * game again from the snapshot before it, so a slow game wants a shorter interval.
 *
 * @param options - What to change.
 *
 * @example
 * ```ts
 * import { configureTimeline } from "@cogs/engine/debug/tools/timeline";
 *
 * configureTimeline({ interval: 10, depth: 600 });
 * ```
 */
function configureTimeline(options: TimelineOptions): void {
    for (const value of [options.interval ?? 1, options.depth ?? 1]) {
        if (value < 1 || Math.floor(value) !== value) {
            throw new Error("configureTimeline: interval and depth must be whole numbers from 1");
        }
    }
    interval = options.interval ?? interval;
    depth = options.depth ?? depth;
}

/**
 * Returns the position of a snapshot or a saved game.
 *
 * @param app - The game.
 * @param ticks - The ticks run by then.
 * @param actions - The actions logged by then.
 */
function positionOf(app: AppHooksGame, ticks: number, actions: number): number {
    return app.host.realTime ? ticks : actions;
}

/**
 * Returns where the game is.
 *
 * @param app - The game.
 */
function currentPosition(app: AppHooksGame): number {
    return positionOf(app, app.host.ticks, app.host.log.length);
}

/**
 * Returns the positions that can be gone to: the oldest, and that of live play.
 *
 * @param from - The timeline.
 */
function keptRange({ app, snapshots, live }: Timeline): { oldest: number; newest: number } {
    const [first] = snapshots;
    return {
        oldest: first === undefined ? 0 : positionOf(app, first.ticks, first.logLength),
        newest: live === undefined ? currentPosition(app) : positionOf(app, live.ticks, live.actions.length),
    };
}

/**
 * Drops the snapshots at a position and after it, and takes one now if it is due or none is left.
 *
 * @param of - The timeline.
 * @param position - The position.
 * @param isDue - Whether one is due.
 */
function updateSnapshots({ app, snapshots }: Timeline, position: number, isDue: boolean): void {
    const kept = snapshots.findIndex(({ ticks, logLength }) => positionOf(app, ticks, logLength) >= position);
    if (kept >= 0) {
        snapshots.splice(kept);
    }
    if (isDue || snapshots.length === 0) {
        snapshots.push(app.host.takeSnapshot());
        snapshots.splice(0, Math.max(0, snapshots.length - depth));
    }
}

/**
 * Makes where the game is live play, forgetting what came after it.
 *
 * @param of - The timeline.
 */
function forgetLater(of: Timeline): void {
    if (of.live !== undefined) {
        of.live = undefined;
        appHooks.inputOpen = undefined;
    }
}

/**
 * Puts live play back as it was left, still paused.
 *
 * @param of - The timeline.
 */
function backToLive(of: Timeline): void {
    if (of.live !== undefined) {
        of.app.host.restore(of.live);
        forgetLater(of);
        of.app.rebuildViews();
    }
}

/**
 * Pauses the game and takes it to a position, or as near as is kept.
 *
 * @param of - The timeline.
 * @param position - The position.
 */
function goTo(of: Timeline, position: number): void {
    const { app, snapshots } = of;
    const { host } = app;
    cogs_native.clock_pause("debug");
    if (of.live === undefined) {
        updateSnapshots(of, currentPosition(app) + 1, false); // a recovery may have rolled the game back
    }
    const { oldest, newest } = keptRange(of);
    if (position >= newest) {
        backToLive(of);
        return;
    }
    const target = Math.max(oldest, position);
    const nearest = [...snapshots].reverse().find(({ ticks, logLength }) => positionOf(app, ticks, logLength) <= target);
    if (nearest === undefined) {
        return; // never, as the oldest is at or before the target
    }
    const live = of.live ?? host.save();
    const replay = { ...live, ticks: host.realTime ? live.ticks : undefined };
    host.restore(savedAt(host.game, replay, nearest, target));
    of.live = live;
    appHooks.inputOpen = () => !cogs_native.clock_paused("debug"); // a stray key would lose what came later
    app.rebuildViews();
}

/**
 * Plays on from where the game is.
 *
 * @param of - The timeline.
 */
function resumeFromHere(of: Timeline): void {
    forgetLater(of);
    updateSnapshots(of, currentPosition(of.app) + 1, false);
    cogs_native.clock_resume("debug");
}

/**
 * Returns the position a number of seconds before the game's.
 *
 * @param of - The timeline.
 * @param seconds - The seconds.
 */
function positionBefore({ app, live }: Timeline, seconds: number): number {
    const { host } = app;
    const { tickRate } = host.game;
    if (tickRate !== undefined) {
        return host.ticks - Math.round(seconds * tickRate);
    }
    const now = live === undefined ? cogs_native.clock_play_time() : (host.log[host.log.length - 1]?.playTime ?? 0);
    return host.log.filter(({ playTime }) => playTime <= now - seconds).length;
}

/**
 * Says where the game is, eg "tick 40, 60 (2.0 s) behind live".
 *
 * @param of - The timeline.
 */
function describePosition(of: Timeline): string {
    const { tickRate } = of.app.host.game;
    const position = currentPosition(of.app);
    const behind = keptRange(of).newest - position;
    const place = `${tickRate === undefined ? "action" : "tick"} ${tostring(position)}`;
    if (behind === 0) {
        return `${place}, live`;
    }
    const seconds = tickRate === undefined ? "" : ` (${string.format("%.1f", behind / tickRate)} s)`;
    return `${place}, ${tostring(behind)}${seconds} behind live`;
}

/** Returns why the game cannot be taken anywhere now, if it cannot. */
function problemNow(): string | undefined {
    if (timeline === undefined) {
        return "there is no game running";
    }
    // the replay player gives the game the actions that follow where it is
    return appHooks.drive === undefined ? undefined : "a replay is playing: wait for its end";
}

/** Draws the window. */
function draw(): void {
    const problem = problemNow();
    if (timeline === undefined || problem !== undefined) {
        imgui.text(problem ?? "");
        return;
    }
    const position = currentPosition(timeline.app);
    const { oldest, newest } = keptRange(timeline);
    let wanted = imgui.sliderNumber(timeline.app.host.realTime ? "tick" : "action", position, oldest, newest, { whole: true });
    imgui.text(describePosition(timeline));
    imgui.beginDisabled(position <= oldest);
    if (imgui.button("Step back")) {
        wanted = position - 1;
    }
    imgui.endDisabled();
    imgui.sameLine();
    imgui.beginDisabled(timeline.live === undefined);
    if (imgui.button("Step forward")) {
        wanted = position + 1;
    }
    imgui.sameLine();
    if (imgui.button("Back to live")) {
        wanted = newest;
    }
    imgui.endDisabled();
    imgui.sameLine();
    imgui.beginDisabled(!cogs_native.clock_paused("debug"));
    if (imgui.button("Resume from here")) {
        resumeFromHere(timeline);
    }
    imgui.endDisabled();
    if (wanted !== position) {
        goTo(timeline, wanted);
    }
}

appHooks.started.push((app) => {
    const { host } = app;
    const started: Timeline = { app, snapshots: [host.takeSnapshot()] };
    timeline = started;
    // whatever plays on from an earlier point, eg the resume command, makes that point live play
    host.listen({
        accepted: () => {
            forgetLater(started);
            const position = currentPosition(app);
            updateSnapshots(started, host.realTime ? position + 1 : position, !host.realTime && position % (interval ?? 1) === 0);
        },
        ticked: (ticks) => {
            forgetLater(started);
            updateSnapshots(started, ticks, ticks % (interval ?? host.game.tickRate ?? 1) === 0);
        },
    });
});

defineCommand({
    name: "rewind",
    help: "takes the game back a number of seconds and pauses it there, eg rewind 2",
    tier: "dev",
    args: [{ name: "seconds", type: "number" }],
    run: ({ seconds }, out) => {
        const problem = seconds > 0 ? problemNow() : "<seconds> must be more than 0";
        if (timeline === undefined || problem !== undefined) {
            out(`rewind: ${problem ?? ""}`);
            return;
        }
        goTo(timeline, positionBefore(timeline, seconds));
        out(`paused at ${describePosition(timeline)}`);
    },
});

defineDisplay({ name: "timeline", title: "Timeline", size: { width: 520, height: 130 }, draw });

export { configureTimeline };
export type { TimelineOptions };
