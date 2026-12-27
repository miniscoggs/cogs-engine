// Reports: files that hold a whole game from its seed, and the error it met if any, so that it can
// be played again elsewhere.

import type { CaughtError } from "../errors/guarded";
import type { GameFailure, GameReplay } from "../game/host";
import { serialisePlain } from "../game/plain_text";
import type { GameAction } from "../rules";
import { decodePersisted, definePersisted } from "../storage/persisted";
import type { AppHooksGame } from "./hooks";

/** The error a report is about. */
interface GameReportError extends CaughtError {
    /** What the rules threw on, whole; this and what follows are absent when it was not the rules that threw. */
    action?: GameAction;
    /** Ticks run before it; absent for a turn-based game. */
    tick?: number;
    /** How many of the replay's actions were applied before it. */
    logLength?: number;
}

/** The game as it was at a point of a report's replay. */
interface GameReportSnapshot {
    state: unknown;
    /** Ticks run by then; absent for a turn-based game. */
    tick?: number;
    /** How many of the replay's actions had been applied. */
    logLength: number;
}

/** What a report's file holds. The engine writes one itself (black_box.cpp) when the script cannot. */
interface GameReport {
    /** What asked for it, eg "command". */
    reason: string;
    build: cogs_native.BuildInfo;
    replay: GameReplay<GameAction>;
    /** Ticks run by the end of the replay; absent for a turn-based game. */
    tick?: number;
    /** The storage_checksum of the text of the final state, or of the snapshot's, which a replay must reach there. */
    stateHash: string;
    /** The app store's state, if the game has one. */
    app?: unknown;
    /** Whether the replay needs a build with the handlers of the game's extension actions. */
    devOnly: boolean;
    error?: GameReportError;
    /** The last state the engine had, only in a report it wrote itself: the state at the end is not known. */
    snapshot?: GameReportSnapshot;
    /** The last lines logged, oldest first; only in a report the engine wrote itself. */
    log?: string[];
}

const REPORT_KIND = "report";
const REPORT_SCHEMA = 1;
const REPORT_FOLDER = "reports";
const SECONDS_A_DAY = 86400;

/**
 * Returns what the rules threw as a report and the engine's record of errors show it.
 *
 * @param failure - The action or tick that failed.
 */
function failureError(failure: GameFailure<GameAction>): GameReportError {
    return {
        what: `game rules: ${failure.action.type}`,
        message: failure.error,
        traceback: failure.traceback,
        action: failure.action,
        tick: failure.tick,
        logLength: failure.logLength,
    };
}

/**
 * Returns a UTC time as text that sorts by time, eg "2026-01-31-235959".
 *
 * @param time - Seconds since 1970.
 */
function timeStamp(time: number): string {
    const days = Math.floor(time / SECONDS_A_DAY);
    const seconds = time - days * SECONDS_A_DAY;
    // the Gregorian calendar in 400-year eras of 146097 days, its years beginning on 1 March
    const marchDays = days + 719468;
    const era = Math.floor(marchDays / 146097);
    const dayOfEra = marchDays - era * 146097;
    const leapDays = Math.floor(dayOfEra / 1460) - Math.floor(dayOfEra / 36524) + Math.floor(dayOfEra / 146096);
    const yearOfEra = Math.floor((dayOfEra - leapDays) / 365);
    const dayOfYear = dayOfEra - (365 * yearOfEra + Math.floor(yearOfEra / 4) - Math.floor(yearOfEra / 100));
    const marchMonth = Math.floor((5 * dayOfYear + 2) / 153);
    const day = dayOfYear - Math.floor((153 * marchMonth + 2) / 5) + 1;
    const month = marchMonth < 10 ? marchMonth + 3 : marchMonth - 9;
    const year = yearOfEra + era * 400 + (month <= 2 ? 1 : 0);
    const hour = Math.floor(seconds / 3600);
    const minute = Math.floor((seconds % 3600) / 60);
    return string.format("%04d-%02d-%02d-%02d%02d%02d", year, month, day, hour, minute, seconds % 60);
}

/** Returns a name no report has yet, without its .json. */
function freshName(): string {
    const taken = cogs_native.storage_list(REPORT_FOLDER);
    const stem = `${REPORT_FOLDER}/${timeStamp(cogs_native.app_wall_time())}`;
    let count = 1;
    while (taken.includes(`${stem}-${tostring(count)}.json`)) {
        count++;
    }
    return `${stem}-${tostring(count)}`;
}

/**
 * Returns the error a report is about: the one given, with its action when it is the rules' last
 * failure, or that failure when none is given.
 *
 * @param app - The game.
 * @param caught - The error given.
 */
function reportedError(app: AppHooksGame, caught: GameReportError | undefined): GameReportError | undefined {
    const last = app.lastFailure === undefined ? undefined : failureError(app.lastFailure);
    if (caught === undefined || last === undefined || caught.action !== undefined) {
        return caught ?? last;
    }
    return caught.what === last.what && caught.message === last.message ? last : caught;
}

/**
 * Writes a report of a running game to a file of its own in the player's folder.
 *
 * @param app - The game.
 * @param reason - What asked for it.
 * @param caught - The error it is about; by default the last one the rules threw, if any has.
 * @returns The file's storage name, or nothing, having logged why, when it was not written.
 */
function saveReport(app: AppHooksGame, reason: string, caught?: GameReportError): string | undefined {
    const replay = app.host.toReplay();
    const report: GameReport = {
        reason,
        build: cogs_native.app_build_info(),
        replay,
        tick: replay.ticks,
        stateHash: cogs_native.storage_checksum(serialisePlain(app.state, "state")),
        app: app.appState,
        devOnly: replay.devOnly ?? false,
        error: reportedError(app, caught),
    };
    const name = freshName();
    const file = definePersisted({ kind: REPORT_KIND, name, schema: REPORT_SCHEMA, defaults: report });
    return file.save(report) ? `${name}.json` : undefined;
}

/**
 * Reads a report's text, raising an error that says why when it is not a whole, undamaged report.
 *
 * @param text - The file's text.
 */
function parseReport(text: string): GameReport {
    return decodePersisted(text, REPORT_KIND, REPORT_SCHEMA) as GameReport;
}

/**
 * Returns the part of a report's replay that ends in the state its stateHash is of.
 *
 * @param report - The report.
 */
function checkedReplay({ replay, snapshot }: GameReport): GameReplay<GameAction> {
    if (snapshot === undefined) {
        return replay;
    }
    return { ...replay, actions: replay.actions.slice(0, snapshot.logLength), ticks: snapshot.tick };
}

export { checkedReplay, failureError, parseReport, saveReport };
export type { GameReport, GameReportError, GameReportSnapshot };
