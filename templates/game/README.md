# A Cogs game

A game made with [Cogs](https://github.com/miniscoggs/cogs-engine). `engine.toml` names the game, the engine version it uses and the targets it supports.

On Windows, run these from an "x64 Native Tools Command Prompt for VS 2022":

```
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

The first configure downloads the engine and makes `.cogs/engine`, the link the editor and the linter need.

[Using Cogs](https://github.com/miniscoggs/cogs-engine/blob/v0.0.1/docs/USING.md) has the tools to install, the other presets, hot reload, tests and crash reports.
