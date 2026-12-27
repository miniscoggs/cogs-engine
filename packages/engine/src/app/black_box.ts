// Feeds the engine's black box: the copy of the running game that C++ keeps, as text, so that it can
// still be saved when the script no longer works or the app crashes.

import type { GameHost, GameHostRecorder } from "../game/host";
import { serialisePlain } from "../game/plain_text";
import { extensionPrefix } from "../game/rebuild";
import type { GameAction } from "../rules";

/**
 * Has the engine's black box follow a game from now on: it always holds what the host's toReplay
 * would return, and the host's last snapshot.
 *
 * @param host - The game's host.
 */
function feedBlackBox<State, Action extends GameAction, Event, Observation, Player>(
    host: GameHost<State, Action, Event, Observation, Player>,
): void {
    const recorder: GameHostRecorder<State, Action> = {
        began: (replay, snapshot) => {
            cogs_native.black_box_begin(serialisePlain(replay.seed, "seed"), replay.stateVersion, host.realTime);
            for (const entry of replay.actions) {
                recorder.logged(entry);
            }
            recorder.ticked(replay.ticks ?? 0);
            recorder.snapshotTaken(snapshot);
        },
        logged: (entry) => {
            cogs_native.black_box_action(serialisePlain(entry, "entry"), extensionPrefix(entry.action) !== undefined);
        },
        ticked: (ticks) => {
            cogs_native.black_box_ticks(ticks);
        },
        snapshotTaken: ({ state, ticks, logLength }) => {
            cogs_native.black_box_snapshot(serialisePlain(state, "state"), ticks, logLength);
        },
    };
    host.record(recorder);
}

export { feedBlackBox };
