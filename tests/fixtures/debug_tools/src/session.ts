// The running game, for the debug code, which loads before it starts.

import type { AppGame } from "@cogs/engine";

import type { PartsAction, PartsState } from "./rules/parts";

interface Session {
    app?: AppGame<PartsState, PartsAction, never, PartsState, unknown>;
    /** Called by the scene's update, for debug code that must run there. */
    inUpdate?: (this: void) => void;
}

const session: Session = {};

export { session };
