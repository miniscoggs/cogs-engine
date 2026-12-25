// @cogs/engine/testing: tests for scripts, run by the headless runner (`cogs_headless test`).
// runTests and nextFailure are what a test bundle exports for the runner; tests use the rest,
// installFakeNatives for view code, fakeConsole for debug commands and fakeDisplays for debug displays.

export { expect, ExpectMatchers } from "./expect";
export { fakeConsole } from "./fake_console";
export type { FakeCommand, FakeConsole } from "./fake_console";
export { fakeDisplays } from "./fake_displays";
export type { FakeDisplay, FakeDisplays, FakeDrawnItem } from "./fake_displays";
export { installFakeNatives } from "./fake_natives";
export type { FakeAssetState, FakeBox, FakeBoxStyle, FakeEvent, FakeFrame, FakeNatives, FakePlayedSound, FakeTween } from "./fake_natives";
export { beforeEach, describe, it, nextFailure, runTests } from "./registry";
export type { TestingHook } from "./registry";
