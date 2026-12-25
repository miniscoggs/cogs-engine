// The console commands the engine's tests run.

import { defineCommand } from "@cogs/engine/debug/commands";

import { session } from "../session";

defineCommand({
    name: "echo",
    help: "prints what it is given",
    tier: "display",
    args: [{ name: "text", type: "rest" }],
    run: ({ text }, out) => out(text),
});

defineCommand({
    name: "pick",
    help: "takes a part out of the box",
    tier: "dev",
    args: [{ name: "part", type: "choice", complete: () => session.app?.state.parts ?? [] }],
    run: ({ part }, out) => {
        session.app?.dispatch({ type: "pick", part });
        out(`picked ${part}`);
    },
});

defineCommand({
    name: "types",
    help: "prints each value it is given with its Lua type",
    tier: "display",
    args: [
        { name: "int", type: "int" },
        { name: "number", type: "number" },
        { name: "bool", type: "bool" },
        { name: "key", type: "key" },
        { name: "word", type: "text", optional: true },
    ],
    run: ({ int, number, bool, key, word }, out) => {
        out([int, number, bool, key, word].map((value) => `${type(value)} ${tostring(value)}`).join(", "));
    },
});

defineCommand({
    name: "fail",
    help: "throws",
    tier: "display",
    run: () => {
        throw new Error("failed on purpose");
    },
});

defineCommand({
    name: "fail_choice",
    help: "throws when its choices are asked for",
    tier: "display",
    args: [
        {
            name: "choice",
            type: "choice",
            complete: () => {
                throw new Error("no choices on purpose");
            },
        },
    ],
    run: () => undefined,
});
