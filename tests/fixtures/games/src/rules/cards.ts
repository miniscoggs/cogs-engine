// A turn-based fixture game: players draw from a seeded shuffled deck. "fumble" changes the state
// and then throws, so the host has something to roll back.

import { createRng, defineGame, shuffle } from "@cogs/engine/rules";
import type { RulesRng } from "@cogs/engine/rules";

interface CardsState {
    rng: RulesRng;
    deck: number[];
    hands: number[][];
    turn: number;
    discarded: number[];
}

type CardsAction = { type: "draw"; player: number } | { type: "discard"; player: number } | { type: "fumble" };

type CardsEvent = { type: "drew"; player: number; card: number } | { type: "discarded"; player: number; card: number };

const PLAYERS = 2;

const cardsGame = defineGame({
    stateVersion: 1,
    initial(seed: number): CardsState {
        const rng = createRng(seed);
        const deck = [1, 2, 3, 4, 5, 6, 7, 8];
        shuffle(rng, deck);
        return { rng, deck, hands: [[], []], turn: 0, discarded: [] };
    },
    apply(state: CardsState, action: CardsAction): CardsEvent[] {
        if (action.type === "fumble") {
            state.deck.pop();
            state.turn = 99;
            throw new Error("fumbled the deck");
        }
        if (action.player !== state.turn) {
            throw new Error("not this player's turn");
        }
        const hand = state.hands[action.player] ?? [];
        state.turn = (state.turn + 1) % PLAYERS;
        if (action.type === "draw") {
            const card = state.deck.pop();
            if (card === undefined) {
                throw new Error("the deck is empty");
            }
            hand.push(card);
            return [{ type: "drew", player: action.player, card }];
        }
        const card = hand.pop();
        if (card === undefined) {
            throw new Error("nothing to discard");
        }
        state.discarded.push(card);
        return [{ type: "discarded", player: action.player, card }];
    },
    observe: (state: CardsState, player: number) => ({ hand: state.hands[player] ?? [], turn: state.turn }),
    legalActions(state: CardsState, player: number): CardsAction[] {
        return player === state.turn ? [{ type: "draw", player }, { type: "discard", player }] : [];
    },
    terminal: (state: CardsState) => state.deck.length === 0,
});

export { cardsGame };
export type { CardsAction, CardsEvent, CardsState };
