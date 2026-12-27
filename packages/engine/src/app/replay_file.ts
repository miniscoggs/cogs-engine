// Playing a replay or a report back from its file, for a game's headless bundle.

import { parsePlain, replayStateText, runReplay, serialisePlain } from "../game";
import type { GameLoggedAction, GameReplay } from "../game";
import { extensionPrefix } from "../game/rebuild";
import { playReplay } from "../game/replay";
import type { Game, GameAction } from "../rules";
import { checkedReplay, parseReport } from "./report";
import type { GameReport, GameReportError } from "./report";

/** Options for {@link replayFile}. */
interface ReplayFileOptions {
    /** The game's version, as startGame is given it; "0.0.0" by default. */
    version?: string;
    /** Fail unless the action a report's error is about is now accepted. */
    expectFixed?: boolean;
}

/** What became of the action a report's error is about. */
type FailingActionOutcome = "reproduced" | "fixed" | "unreachable";

/**
 * Applies the action the rules threw on again, where they threw on it.
 *
 * @param game - The game.
 * @param replay - The report's recording.
 * @param error - The report's error.
 * @param action - Its action.
 */
function retryFailingAction<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    replay: GameReplay<Action>,
    error: GameReportError,
    action: Action,
): FailingActionOutcome {
    const applied = error.logLength ?? 0;
    if (applied > replay.actions.length || (error.tick ?? 0) > (replay.ticks ?? 0)) {
        return "unreachable"; // the game was rolled back to before it
    }
    const { host } = playReplay(game, { ...replay, actions: replay.actions.slice(0, applied), ticks: error.tick });
    const result = action.type === "tick" ? host.tick() : host.dispatch(action, 0);
    if (result.ok) {
        return "fixed";
    }
    if (result.failure.error !== error.message) {
        print(`the failing action now throws: ${result.failure.error}`);
    }
    return "reproduced";
}

/**
 * Returns whether the game can apply every extension action of a recording, printing which it cannot.
 *
 * @param game - The game.
 * @param actions - The recording's actions.
 */
function hasExtensions<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    actions: readonly GameLoggedAction<Action>[],
): boolean {
    for (const { action } of actions) {
        const prefix = extensionPrefix(action);
        if (prefix !== undefined && game.extensions[prefix] === undefined) {
            print(
                `the report holds ${action.type}, which this bundle cannot apply: replay it with a bundle whose ` +
                    "entry imports the game's debug code",
            );
            return false;
        }
    }
    return true;
}

/**
 * Prints what a report is of, and a warning when it was made by another version.
 *
 * @param report - The report.
 * @param gameVersion - This bundle's version of the game.
 */
function describeReport(report: GameReport, gameVersion: string): void {
    const { build, reason, replay } = report;
    print(`report: ${reason}, ${tostring(replay.actions.length)} actions, ${build.configuration} build on ${build.platform}`);
    const engineVersion = cogs_native.app_engine_version();
    // not the script's hash, which this bundle never shares with the app's
    if (build.engineVersion !== engineVersion || build.gameVersion !== gameVersion) {
        print(
            `warning: the report is from game ${build.gameVersion} on engine ${build.engineVersion}, ` +
                `this is game ${gameVersion} on engine ${engineVersion}`,
        );
    }
}

/**
 * Plays a report's game again and prints how it compares.
 *
 * @param game - The game.
 * @param report - The report.
 * @param options - See {@link ReplayFileOptions}.
 * @returns Whether it passed.
 */
function replayReport<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    report: GameReport,
    options: ReplayFileOptions,
): boolean {
    describeReport(report, options.version ?? "0.0.0");
    const replay = report.replay as GameReplay<Action>;
    if (!hasExtensions(game, replay.actions)) {
        return false;
    }
    if (report.snapshot !== undefined) {
        print(`checked where the engine last had the state, after ${tostring(report.snapshot.logLength)} actions`);
    }
    const { rejections, state } = runReplay(game, checkedReplay(report) as GameReplay<Action>);
    for (const rejection of rejections) {
        print(`replay: rejected ${rejection.action.type}: ${rejection.error}`);
    }
    const hash = cogs_native.storage_checksum(serialisePlain(state, "state"));
    const matches = hash === report.stateHash;
    print(`final state hash ${hash}: ${matches ? "state matches" : `state differs, the report has ${report.stateHash}`}`);

    const action = report.error?.action as Action | undefined;
    if (report.error === undefined || action === undefined) {
        if (options.expectFixed === true) {
            print("the report has no failing action to be fixed");
        }
        return matches && options.expectFixed !== true;
    }
    const outcome = retryFailingAction(game, replay, report.error, action);
    print(`failing action: ${outcome === "unreachable" ? "not replayed, as the game was rolled back past it" : outcome}`);
    return matches && (options.expectFixed !== true || outcome === "fixed");
}

/**
 * Plays a replay or a report back from its file's text: what a game's headless bundle does in the
 * runReplay function it exports to `cogs_headless replay`.
 *
 * @param game - The game it was recorded with.
 * @param text - The file's text.
 * @param options - See {@link ReplayFileOptions}.
 * @returns For a replay the final state as text, which the runner prints the hash of; for a report,
 *     having printed how it went, whether the final state is the report's.
 *
 * @example
 * ```ts
 * import { replayFile } from "@cogs/engine";
 *
 * function runReplay(text: string, expectFixed: boolean): string | boolean {
 *     return replayFile(countGame, text, { expectFixed });
 * }
 *
 * export { runReplay };
 * ```
 */
function replayFile<State, Action extends GameAction, Event, Observation, Player>(
    game: Game<State, Action, Event, Observation, Player>,
    text: string,
    options: ReplayFileOptions = {},
): string | boolean {
    const file = parsePlain(text);
    const isReport = typeof file === "object" && file !== null && "header" in file;
    return isReport ? replayReport(game, parseReport(text), options) : replayStateText(game, text);
}

export { replayFile };
export type { ReplayFileOptions };
