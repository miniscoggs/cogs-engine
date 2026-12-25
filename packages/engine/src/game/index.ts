// The game structure runtime: hosting a game's rules, rollback, replays and plain-data snapshots.

export { GameHost } from "./host";
export type {
    GameFailure,
    GameHostListener,
    GameHostOptions,
    GameHostSaved,
    GameLoggedAction,
    GameReplay,
    GameStampedEvent,
    GameStepResult,
} from "./host";
export { checkPlain, clonePlain } from "./plain_data";
export { parsePlain, serialisePlain } from "./plain_text";
export { savedAt } from "./rebuild";
export type { GameSnapshot } from "./rebuild";
export { parseReplay, replayStateText, runReplay, serialiseReplay } from "./replay";
export type { GameReplayOptions, GameReplayResult } from "./replay";
