// Progress: what a player has achieved over all their games, kept so that two copies of it, eg from
// two devices, always combine into one.

import { PersistedFile } from "./persisted";
import type { PersistedDefinition } from "./persisted";

/** What {@link defineProgress} is given. */
interface ProgressDefinition<Data extends object> extends Pick<PersistedDefinition<Data>, "schema" | "defaults"> {
    /** The file's name without .json; "progress" by default. */
    name?: string;
    /**
     * Combines two copies, eg the higher score and the levels either has done. The order must not
     * matter, and merging a copy with itself must change nothing. It may change and return what it
     * is given.
     */
    merge: (this: void, left: Data, right: Data) => Data;
}

/** A game's progress file, as {@link defineProgress} makes it. */
type ProgressFile<Data extends object> = PersistedFile<Data>;

/**
 * Describes the file that keeps a player's progress.
 *
 * @param definition - The schema version, the defaults and how two copies combine.
 * @returns The file, to load, save and merge.
 *
 * @example
 * ```ts
 * import { defineProgress } from "@cogs/engine";
 *
 * const progress = defineProgress({
 *     schema: 1,
 *     defaults: { best: 0 },
 *     merge: (left, right) => ({ best: Math.max(left.best, right.best) }),
 * });
 *
 * const { data } = progress.load();
 * progress.save(progress.merge(data, { best: 12 }));
 * ```
 */
function defineProgress<Data extends object>(definition: ProgressDefinition<Data>): ProgressFile<Data> {
    return new PersistedFile({ ...definition, kind: "progress", name: definition.name ?? "progress" });
}

export { defineProgress };
export type { ProgressDefinition, ProgressFile };
