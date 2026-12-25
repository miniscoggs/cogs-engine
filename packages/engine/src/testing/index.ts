// @cogs/engine/testing: tests for scripts, run by the headless runner (`cogs_headless test`).
// runTests and nextFailure are what a test bundle exports for the runner; tests use the rest,
// installFakeNatives for view code and fakeConsole for debug commands.

export { expect, ExpectMatchers } from "./expect";
export { fakeConsole } from "./fake_console";
export type { FakeCommand, FakeConsole } from "./fake_console";
export { installFakeNatives } from "./fake_natives";
export type { FakeAssetState, FakeBox, FakeBoxStyle, FakeEvent, FakeFrame, FakeNatives, FakePlayedSound, FakeTween } from "./fake_natives";
export { beforeEach, describe, it, nextFailure, runTests } from "./registry";
export type { TestingHook } from "./registry";
