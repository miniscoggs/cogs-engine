// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

/**
 * Writes one line to the engine's log, the same place as Lua's print.
 *
 * @param message - The text to log.
 *
 * @example
 * ```ts
 * import { log } from "@cogs/engine";
 *
 * log("level loaded");
 * ```
 */
function log(message: string): void {
    cogs_native.log(message);
}

export { log };
export {
    checkPlain,
    clonePlain,
    GameHost,
    parsePlain,
    parseReplay,
    replayStateText,
    runReplay,
    serialisePlain,
    serialiseReplay,
} from "./game";
export type {
    GameFailure,
    GameHostOptions,
    GameLoggedAction,
    GameReplay,
    GameReplayOptions,
    GameReplayResult,
    GameStampedEvent,
    GameStepResult,
} from "./game";
