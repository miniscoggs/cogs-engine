# Cogs

Cogs is a C++20 game engine built on SDL3 and WebGPU (Dawn natively, Emdawnwebgpu on the web). It targets Windows, macOS and the web.

The engine is being built in foundations. Foundation 1 puts the engine on screen everywhere: a window and fixed-timestep loop, a render interface, sprites, MSDF text, input, audio, a debug overlay and CI.

## Build and test

```
python tools/verify.py
```

This configures, builds and tests the native debug preset and `web-debug`, then runs the playground. It finds Visual Studio and the Emscripten SDK itself, so it works from a plain shell. `--quick` is native only, `--full` adds the release presets, `--preset <name>` runs one preset from [CMakePresets.json](./CMakePresets.json). The tools and versions it expects are listed in [docs/TOOLCHAINS.md](./docs/TOOLCHAINS.md).

## Learning guide

[docs/learn/OUTLINE.md](./docs/learn/OUTLINE.md) is the outline of a learning guide written from the decisions made while building Foundation 1.
