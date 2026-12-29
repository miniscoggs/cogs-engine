# A Cogs game

A game made with [Cogs](https://github.com/miniscoggs/cogs-engine). `engine.toml` names the game, the engine version it uses and the targets it supports.

[Install `cogs`](https://github.com/miniscoggs/cogs-cli#installing) and, on Windows or macOS, the system's compiler (`cogs doctor` says whether it is there). Then, in this folder:

```
cogs run                        build the game and play it
cogs test                       build it and run its tests
cogs build --profile release    build what players get
```

The first of them downloads the engine and the tools that build it, and makes `.cogs/engine`, the link the editor and the linter need.

New to Cogs? Read [Getting started](https://github.com/miniscoggs/cogs-engine/blob/v0.0.1/docs/GETTING-STARTED.md), then [Concepts](https://github.com/miniscoggs/cogs-engine/blob/v0.0.1/docs/CONCEPTS.md).

[Using Cogs](https://github.com/miniscoggs/cogs-engine/blob/v0.0.1/docs/USING.md) has the compiler to install, the other targets, hot reload, tests and crash reports.
