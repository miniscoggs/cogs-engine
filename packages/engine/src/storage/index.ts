// The player's files: plain data kept between runs, and progress, whose copies can be merged.

export { definePersisted, PersistedFile } from "./persisted";
export type { PersistedDefinition, PersistedLoad, PersistedOutcome } from "./persisted";
export { defineProgress } from "./progress";
export type { ProgressDefinition, ProgressFile } from "./progress";
