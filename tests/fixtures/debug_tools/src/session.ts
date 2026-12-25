// The running game, for the debug code, which loads before it starts.

import type { AppGame } from "@cogs/engine";

import type { PartsAction, PartsState } from "./rules/parts";

const session: { app?: AppGame<PartsState, PartsAction, never, PartsState, unknown> } = {};

export { session };
