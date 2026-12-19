// The hot reload fixture's rules, made in several versions: a real-time game that counts ticks and
// added amounts. Each entry file (v1.ts and on) is one version of the game's code.

import { defineGame } from "@cogs/engine/rules";

interface ReloadState {
    ticks: number;
    count: number;
}

type ReloadAction = { type: "tick" } | { type: "add"; amount: number };

type ReloadEvent = { type: "added"; count: number };

/** How a version of the rules differs from the first. */
interface ReloadRulesOptions {
    stateVersion: number;
    onStateVersionChange?: "restart" | "replay";
    /** Amounts from this one up are rejected. */
    rejectFrom?: number;
}

/**
 * Makes one version of the fixture's rules.
 *
 * @param options - How it differs from the first version.
 */
function makeReloadGame(options: ReloadRulesOptions) {
    const rejectFrom = options.rejectFrom ?? Infinity;
    return defineGame({
        stateVersion: options.stateVersion,
        onStateVersionChange: options.onStateVersionChange,
        tickRate: 30,
        initial(): ReloadState {
            return { ticks: 0, count: 0 };
        },
        apply(state: ReloadState, action: ReloadAction): ReloadEvent[] {
            if (action.type === "tick") {
                state.ticks++;
                return [];
            }
            if (action.amount >= rejectFrom) {
                throw new Error(`amounts from ${tostring(rejectFrom)} up are rejected`);
            }
            state.count += action.amount;
            return [{ type: "added", count: state.count }];
        },
        observe(state: ReloadState): ReloadState {
            return state;
        },
        legalActions(): ReloadAction[] {
            return [{ type: "add", amount: 1 }];
        },
        terminal(): boolean {
            return false;
        },
    });
}

export { makeReloadGame };
export type { ReloadAction, ReloadEvent, ReloadState };
