# Cogs

Cogs is a C++20 game engine built on SDL3 and WebGPU (Dawn natively, Emdawnwebgpu on the web). It targets Windows, macOS and the web.

The engine is being built in foundations. Foundation 1 puts the engine on screen everywhere: a window and fixed-timestep loop, a render interface, sprites, MSDF text, input, audio, a debug overlay and CI.

## Build and test

```
python tools/verify.py
```

This configures, builds and tests the native debug preset and `web-debug`, then runs the playground for a few frames, failing if it reports a WebGPU error, did not load its `sprites/cog` texture, `fonts/inter` font or `audio/click` sound, drew no sprites or needed more than 3 draw calls for its last frame, did not draw the debug overlay on its `--overlay` run (debug presets), or its exit report of memory by category shows none counted for SDL (on web it checks the page, script and wasm were emitted; open `build/web-debug/apps/playground/playground.html` through a local web server to see it). It finds Visual Studio and the Emscripten SDK itself, so it works from a plain shell. `--quick` is native only, `--full` adds the release presets, a check that editing an included shader rebuilds the generated `shaders.h`, a check that the committed test assets match their generator and a check that no Dear ImGui code is in the release playground, `--preset <name>` runs one preset from [CMakePresets.json](./CMakePresets.json). Run the playground yourself with `--frames N --exit` to stop after N frames, `--software` to render on the CPU (WARP), `--capture <file.png>` to save the last frame and `--overlay` to start with the debug overlay shown (debug builds; F1 toggles it). In the playground Escape quits, Space, Enter or a tap counts a `confirm` (printed on quit) and plays a click, Backspace (`cancel`) plays a chime, P pauses the cogs, and a click or touch moves the nearest cog under the pointer. The tools and versions it expects are listed in [docs/TOOLCHAINS.md](./docs/TOOLCHAINS.md).

Shaders are WGSL in [shaders/](./shaders); a line `#include "common.wgsl"` is resolved at build time by [cmake/cogs_shaders.cmake](./cmake/cogs_shaders.cmake), and C++ includes the results from `shaders.h` as `cogs::shaders::<name>`.

Native builds need the pinned Dawn. Until its packages are published, build it once with `python tools/dawn/build.py` (into `.cache/dawn/local`, about 5 minutes on Windows) or point the CMake cache variable `COGS_DAWN_LOCAL_DIR` at a Dawn install; [cmake/cogs_dawn.cmake](./cmake/cogs_dawn.cmake) explains the lookup order. Web builds download Dawn's Emdawnwebgpu package at configure time.

## Learning guide

[docs/learn/OUTLINE.md](./docs/learn/OUTLINE.md) is the outline of a learning guide written from the decisions made while building Foundation 1.
