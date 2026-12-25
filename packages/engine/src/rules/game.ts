// defineGame: the one structure every game's rules take. The engine runs a definition through a
// GameHost; nothing here keeps state of its own.

/** Any action: a plain table with a type naming it. */
interface GameAction {
    type: string;
}

/** The action a real-time game receives once per fixed step. */
interface GameTickAction {
    type: "tick";
}

/**
 * Applies the actions of one prefix, eg every "cheat.<name>", as a game's own apply does its actions:
 * it changes the state in place, keeps it plain data and returns the events it caused.
 */
type GameExtension<State, Event> = (this: void, state: State, action: GameAction) => Event[];

/** What both kinds of game define; see {@link defineGame}. */
interface GameRules<State, Action extends GameAction, Event, Observation, Player> {
    /**
     * Bumped whenever the shape of State changes, so hot reload and replays know saved state no
     * longer fits.
     */
    stateVersion: number;
    /** The starting state for a seed; draw randomness from a generator kept in it (createRng). */
    initial(seed: number): State;
    /**
     * Changes state for one action and returns the events it caused. Check the action fully
     * before changing anything; a throw is rolled back by the host.
     */
    apply(state: State, action: Action): Event[];
    /** What a player may see of the state. */
    observe(state: State, player: Player): Observation;
    /** The actions a player may take now. */
    legalActions(state: State, player: Player): Action[];
    /** Whether the game is over. */
    terminal(state: State): boolean;
    /**
     * What hot reload does when stateVersion changes: start again ("restart", the default), or
     * replay the action log into the new rules ("replay").
     */
    onStateVersionChange?: "restart" | "replay";
    /**
     * Applies actions that are not the game's own, by the part of their type before its first dot.
     * The game's own action types therefore have no dot.
     */
    extensions?: Record<string, GameExtension<NoInfer<State>, NoInfer<Event>>>;
}

/** A turn-based game: no clock, so apply runs only for dispatched actions. */
interface GameTurnRules<State, Action extends GameAction, Event, Observation, Player>
    extends GameRules<State, Action, Event, Observation, Player> {
    tickRate?: undefined;
}

/** A real-time game: apply also receives a tick action tickRate times a second. */
interface GameRealTimeRules<State, Action extends GameAction, Event, Observation, Player>
    extends GameRules<State, Action, Event, Observation, Player> {
    /** Fixed steps per second, a whole number. */
    tickRate: number;
}

/** A game as defineGame returns it, with its defaults filled in. */
type Game<State, Action extends GameAction, Event, Observation = State, Player = number> = (
    | GameTurnRules<State, Action, Event, Observation, Player>
    | GameRealTimeRules<State, Action, Event, Observation, Player>
) & {
    onStateVersionChange: "restart" | "replay";
    /** Whoever adds actions to a game it did not define puts their function here. */
    extensions: Record<string, GameExtension<State, Event>>;
};

/** Makes a real-time definition fail to type-check when its action union has no tick. */
type GameNeedsTick<Action> = [GameTickAction] extends [Action]
    ? unknown
    : { tickActionMissing: "a real-time game's action union must include { type: \"tick\" }" };

/**
 * Defines a game: its rules as plain functions over plain-data state. The state, action, event,
 * observation and player types are inferred from the functions, so annotate apply's parameters
 * and return type.
 *
 * Giving tickRate makes the game real-time: its action union must include `{ type: "tick" }`,
 * which the host applies once per fixed step. Without it the game is turn-based and has no
 * clock.
 *
 * @param definition - The rules; see {@link GameRules}.
 * @returns The game, for a GameHost or a replay.
 *
 * @example
 * ```ts
 * import { defineGame } from "@cogs/engine/rules";
 *
 * interface CountState { count: number }
 * type CountAction = { type: "add"; amount: number };
 * type CountEvent = { type: "added"; total: number };
 *
 * const countGame = defineGame({
 *     stateVersion: 1,
 *     initial: (): CountState => ({ count: 0 }),
 *     apply(state: CountState, action: CountAction): CountEvent[] {
 *         state.count += action.amount;
 *         return [{ type: "added", total: state.count }];
 *     },
 *     observe: (state: CountState, _player: number) => state,
 *     legalActions: (): CountAction[] => [{ type: "add", amount: 1 }],
 *     terminal: (state: CountState) => state.count >= 10,
 * });
 * ```
 */
function defineGame<State, Action extends GameAction, Event, Observation, Player>(
    definition: GameTurnRules<State, Action, Event, Observation, Player>,
): Game<State, Action, Event, Observation, Player>;
function defineGame<State, Action extends GameAction, Event, Observation, Player>(
    definition: GameRealTimeRules<State, Action, Event, Observation, Player> & GameNeedsTick<Action>,
): Game<State, Action, Event, Observation, Player>;
function defineGame<State, Action extends GameAction, Event, Observation, Player>(
    definition:
        | GameTurnRules<State, Action, Event, Observation, Player>
        | GameRealTimeRules<State, Action, Event, Observation, Player>,
): Game<State, Action, Event, Observation, Player> {
    const tickRate = definition.tickRate;
    if (tickRate !== undefined && (Math.floor(tickRate) !== tickRate || tickRate < 1)) {
        error("defineGame: tickRate must be a whole number of steps per second", 2);
    }
    return {
        ...definition,
        onStateVersionChange: definition.onStateVersionChange ?? "restart",
        extensions: { ...definition.extensions },
    };
}

export { defineGame };
export type { Game, GameAction, GameExtension, GameRealTimeRules, GameRules, GameTickAction, GameTurnRules };
