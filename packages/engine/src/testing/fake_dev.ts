// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../debug/dev/native.d.ts" />

// A fake of the developer tools' natives. Like fake_console.ts it is in cogs_native once imported,
// before the debug code a test imports, and is shared by every test in a bundle.

/** What debug code told the fake developer tools. */
interface FakeDev {
    /** Whether the last replay to finish matched its report; nothing until one has. */
    replayMatched: boolean | undefined;
}

const fakeDev: FakeDev = { replayMatched: undefined };

const fakes: Pick<typeof cogs_native, "dev_replay_text" | "dev_replay_finished"> = {
    dev_replay_text: () => undefined,
    dev_replay_finished: (matches) => {
        fakeDev.replayMatched = matches;
    },
};
Object.assign(cogs_native, fakes);

export { fakeDev };
export type { FakeDev };
