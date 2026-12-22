// The player's best score, kept between runs.

import { defineProgress } from "@cogs/engine";

const progress = defineProgress({
    schema: 1,
    defaults: { best: 0 },
    merge: (left, right) => ({ best: Math.max(left.best, right.best) }),
});

let record = { best: 0 };

/** Reads the file; call it once startGame runs. */
function loadRecords(): void {
    record = progress.load().data;
}

/**
 * Keeps a finished game's score if it is the best yet.
 *
 * @param score - The score.
 */
function recordScore(score: number): void {
    if (score > record.best) {
        record = progress.merge(record, { best: score });
        progress.save(record);
    }
}

/** Returns the best score of any game finished so far. */
function bestScore(): number {
    return record.best;
}

export { bestScore, loadRecords, recordScore };
