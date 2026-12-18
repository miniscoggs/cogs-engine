import { checkMove, score } from "./rules";

export function total(): number {
    return score([1, 2, 3]);
}

export function move(steps: number): number {
    const doubled = checkMove(steps); // not a tail call, so the traceback keeps this frame
    return doubled;
}

export function hasGlobalRequire(): boolean {
    return (_G as Record<string, unknown>)["require"] !== undefined;
}
