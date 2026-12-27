# A Cogs game

A game made with [Cogs](https://github.com/miniscoggs/cogs-engine). `engine.toml` names the game, the engine version it uses and the targets it supports.

```
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

`CMakePresets.json` lists the other presets: `-debug` has every debug tool, `-diagnostic` is optimised and has the debug displays, and `-release` is what players get. Those two are staged in `build/<preset>/dist/<name>/`, a folder that runs wherever it is copied. On Windows, run these from a Visual Studio developer prompt. The first configure downloads the engine and makes `.cogs/engine`, the link the editor and the linter need.
