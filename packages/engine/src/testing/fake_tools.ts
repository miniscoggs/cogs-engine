// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../debug/tools/native.d.ts" />

// A fake of the write tools' natives, in cogs_native once imported, as fake_console.ts's are.

const fakes: Pick<typeof cogs_native, "tools_linked"> = { tools_linked: () => true };
Object.assign(cogs_native, fakes);
