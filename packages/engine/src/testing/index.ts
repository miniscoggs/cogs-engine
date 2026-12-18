// @cogs/engine/testing: tests for scripts, run by the headless runner (`cogs_headless test`).
// runTests and nextFailure are what a test bundle exports for the runner; tests use the rest.

export { expect, ExpectMatchers } from "./expect";
export { beforeEach, describe, it, nextFailure, runTests } from "./registry";
export type { TestingHook } from "./registry";
