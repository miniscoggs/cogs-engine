// @cogs/engine/testing: tests for scripts, run by the headless runner (`cogs_headless test`).
// runTests and nextFailure are what a test bundle exports for the runner; tests use the rest,
// installFakeNatives for view code.

export { expect, ExpectMatchers } from "./expect";
export { installFakeNatives } from "./fake_natives";
export type { FakeAssetState, FakeBox, FakeEvent, FakeFrame, FakeNatives } from "./fake_natives";
export { beforeEach, describe, it, nextFailure, runTests } from "./registry";
export type { TestingHook } from "./registry";
