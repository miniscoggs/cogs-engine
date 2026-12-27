// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

// Plays the report that `--replay` names on screen: the game starts from its seed and is given its
// logged actions, each on its tick, while the player's input is shut out. Imported by a game's debug
// entry.

import { appHooks } from "../../app/hooks";
import type { AppHooksGame } from "../../app/hooks";
import { checkedReplay, parseReport } from "../../app/report";
import type { GameReport } from "../../app/report";
import { serialisePlain } from "../../game/plain_text";
import { replaySteps } from "../../game/replay";
import requireLibrary from "../require_library";

requireLibrary("dev/replay_player", "dev", "dev_replay_text");

const SECONDS_AN_ACTION = 0.3; // in a turn-based game, to be followed by eye

/**
 * Returns whether a game's state is a report's.
 *
 * @param app - The game.
 * @param report - The report.
 */
function stateMatches(app: AppHooksGame, report: GameReport): boolean {
    return cogs_native.storage_checksum(serialisePlain(app.state, "state")) === report.stateHash;
}

/**
 * Ends a replay: holds the game as it is, for a developer to look at, and says whether its state was
 * the report's.
 *
 * @param matches - Whether it was.
 */
function finish(matches: boolean): void {
    appHooks.drive = undefined;
    appHooks.inputOpen = undefined;
    cogs_native.clock_pause("debug");
    cogs_native.log(`cogs-debug: replay finished: state ${matches ? "matches" : "differs"}`);
    cogs_native.dev_replay_finished(matches);
}

/**
 * Asks for a tick when one is due while a menu holds the clock: the report was saved with it open, and
 * nobody can close it now.
 *
 * @param app - The game.
 * @param waited - Real seconds since the last tick.
 * @returns Whether it asked.
 */
function stepThroughMenu(app: AppHooksGame, waited: number): boolean {
    const isHeld = !cogs_native.clock_paused() || cogs_native.clock_paused("debug") || cogs_native.clock_paused("background");
    const isShown = app.scenes === undefined || app.scenes.stackIds.length > 0;
    if (isHeld || !isShown || waited * (app.host.game.tickRate ?? 1) < 1) {
        return false;
    }
    cogs_native.clock_step();
    return true;
}

/**
 * Has a game that just started follow a report's recording, from wherever a hot reload left it.
 *
 * @param app - The game.
 * @param report - The report.
 */
function follow(app: AppHooksGame, report: GameReport): void {
    const { host } = app;
    const { replay } = report;
    if (host.game.stateVersion !== replay.stateVersion) {
        cogs_native.log(
            `cogs-debug: replay skipped: its stateVersion is ${tostring(replay.stateVersion)}, the game's ${tostring(host.game.stateVersion)}`,
        );
        return;
    }
    if (host.log.length > replay.actions.length || host.ticks > (replay.ticks ?? 0)) {
        return; // played on past its end before a hot reload
    }
    const steps = replaySteps(replay, { ticks: host.ticks, actions: host.log.length });
    let next = steps.next();
    let waited = 0;
    const checked = checkedReplay(report); // may end before the replay does
    let matches = false;
    const check = (): void => {
        if (host.log.length === checked.actions.length && host.ticks === (checked.ticks ?? 0)) {
            matches = stateMatches(app, report);
        }
    };
    check();
    appHooks.inputOpen = () => false;
    appHooks.drive = (_app, batch) => {
        let ticksLeft = batch.ticks;
        waited = ticksLeft > 0 || cogs_native.clock_paused("debug") ? 0 : waited + batch.delta;
        while (next.done !== true) {
            const step = next.value;
            if (step === "tick") {
                if (ticksLeft === 0) {
                    waited = stepThroughMenu(app, waited) ? 0 : waited;
                    return;
                }
                ticksLeft--;
                if (!app.tick()) {
                    break; // it would be rolled back for ever
                }
            } else {
                if (!host.realTime) {
                    if (waited < SECONDS_AN_ACTION) {
                        return;
                    }
                    waited = 0;
                }
                app.dispatch(step.action);
            }
            check();
            next = steps.next();
        }
        finish(matches);
    };
}

/**
 * Has the game that starts next play a report instead of a new game.
 *
 * @param text - The report's text; one that cannot be used is logged, and the game starts as ever.
 */
function playReport(text: string): void {
    const [parsed, report] = pcall(parseReport, text);
    if (!parsed) {
        cogs_native.log(`cogs-debug: replay skipped: ${tostring(report)}`);
        return;
    }
    appHooks.seed = () => report.replay.seed;
    appHooks.appState = () => report.app;
    appHooks.started.push((app) => {
        follow(app, report);
    });
}

const text = cogs_native.dev_replay_text();
if (text !== undefined) {
    playReport(text);
}

export { playReport };
