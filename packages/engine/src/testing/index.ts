// @cogs/engine/testing: tests for scripts, run by the headless runner (`cogs_headless test`).
// runTests and nextFailure are what a test bundle exports for the runner; tests use the rest,
// installFakeNatives for view code, fakeConsole for debug commands,
// fakeDisplays for debug displays and fakeDev for the developer tools; the write tools are faked too.

export { expect, ExpectMatchers } from "./expect";
export { fakeConsole } from "./fake_console";
export type { FakeCommand, FakeConsole } from "./fake_console";
export { fakeDev } from "./fake_dev";
export type { FakeDev } from "./fake_dev";
export { fakeDisplays } from "./fake_displays";
export type { FakeDisplay, FakeDisplays, FakeDrawnItem } from "./fake_displays";
export { installFakeNatives } from "./fake_natives";
export type { FakeAssetState, FakeBlackBox, FakeBox, FakeBoxStyle, FakeEvent, FakeFrame, FakeNatives, FakePlayedSound, FakeTween } from "./fake_natives";
import "./fake_tools";
export { beforeEach, describe, it, nextFailure, runTests } from "./registry";
export type { TestingHook } from "./registry";
