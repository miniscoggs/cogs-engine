# Cogs

Cogs is a C++20 game engine built on SDL3 and WebGPU (Dawn natively, Emdawnwebgpu on the web). It targets Windows, macOS and the web.

The engine is being built in foundations. Foundation 1 puts the engine on screen everywhere: a window and fixed-timestep loop, a render interface, sprites, MSDF text, input, audio, a debug overlay and CI.

## Build and test

```
python tools/verify.py
```

This configures, builds and tests the native debug preset and `web-debug`, then runs the playground for a few frames, failing if it reports a WebGPU error, did not load its `sprites/cog` texture, `fonts/inter` font or `audio/click` sound, drew no sprites or needed more than 3 draw calls for its last frame, did not draw the debug overlay on its `--overlay` run (debug presets), or its exit report of memory by category shows none counted for SDL (on web it checks the page, script and wasm were emitted; open `build/web-debug/apps/playground/playground.html` through a local web server to see it). It finds Visual Studio and the Emscripten SDK itself, so it works from a plain shell. `--quick` is native only, `--full` adds the release presets, a check that editing an included shader rebuilds the generated `shaders.h`, a check that the committed test assets match their generator, a check that no Dear ImGui code is in the release playground, an [actionlint](https://github.com/rhysd/actionlint) pass over the workflows ([tools/lint_workflows.py](./tools/lint_workflows.py), which downloads the pinned binary into `.cache/tools/`) and the scripted smoke run ([tools/tests/smoke.py](./tools/tests/smoke.py): the `f1_smoke` scene for 180 frames on WARP with [tests/fixtures/f1_smoke.sim](./tests/fixtures/f1_smoke.sim) as input, which must play one sound, move one cog and write `build/f1_smoke.png` and `build/f1_smoke.log`), `--preset <name>` runs one preset from [CMakePresets.json](./CMakePresets.json). Run the playground yourself with `--frames N --exit` to stop after N frames, `--software` to render on the CPU (WARP), `--capture <file.png>` to save the last frame `--overlay` to start with the debug overlay shown (debug builds; F1 toggles it), `--scene <name>` to pick a scene (`f1_smoke`, the default; `clear`, `triangle`, `placeholder` and `text_sizes` exist for documentation screenshots) and `--simulate <file>` to play an input script: one `frame action` (presses and releases a key bound to the action) or `frame pointer x y` (a left click at window pixels) per line, frames counted from 0, `#` for comments. On quit the playground prints a one-line JSON summary last (frames, ticks, draw calls, sprites, confirms, voices played, pointer moves, GPU errors and memory peaks). The playground's content lives in [apps/playground/scenes/](./apps/playground/scenes) behind a small `Scene` interface of its own. In the `f1_smoke` scene Escape quits, Space, Enter or a tap counts a `confirm` (printed on quit) and plays a click, Backspace (`cancel`) plays a chime, P pauses the cogs, and a click or touch moves the nearest cog under the pointer. The tools and versions it expects are listed in [docs/TOOLCHAINS.md](./docs/TOOLCHAINS.md).

`python tools/verify.py --full` is the single command that proves the local build. [TESTING.md](./TESTING.md) walks through running the playground on Windows and in Chrome and what each feature should look and sound like.

Shaders are WGSL in [shaders/](./shaders); a line `#include "common.wgsl"` is resolved at build time by [cmake/cogs_shaders.cmake](./cmake/cogs_shaders.cmake), and C++ includes the results from `shaders.h` as `cogs::shaders::<name>`.

Native builds download the pinned Dawn from this repository's GitHub Releases at configure time and check its SHA-256. To use another build, run `python tools/dawn/build.py` (into `.cache/dawn/local`, about 5 minutes on Windows) or point the CMake cache variable `COGS_DAWN_LOCAL_DIR` at a Dawn install; [cmake/cogs_dawn.cmake](./cmake/cogs_dawn.cmake) explains the lookup order. Web builds download Dawn's Emdawnwebgpu package at configure time.

## CI

[.github/workflows/ci.yml](./.github/workflows/ci.yml) runs `python tools/verify.py --preset <preset>` on every push and pull request for `windows-msvc-debug`, `macos-debug` and `web-debug` (the Windows job also runs the scripted smoke and uploads `f1_smoke.png` and its log), and builds `windows-msvc-release` and `web-release` for size. Each job uploads the playground and appends a size table from `python tools/report_sizes.py --preset <preset>` to its summary (the executable natively; on web the `.js`, `.wasm` and `.data` a browser downloads, and their total). [.github/workflows/dawn.yml](./.github/workflows/dawn.yml), run by hand, builds and packages Dawn on Windows and macOS, adds the matching Emdawnwebgpu package and publishes all three as the release `dawn-<tag>-<toolchain key>` with a `SHA256SUMS` file; its summary prints the `cmake/dawn_version.cmake` lines that switch native builds to it. Neither workflow has run yet: [docs/BRINGUP.md](./docs/BRINGUP.md) lists what to check first.

## Licence

Cogs is released under the [MIT License](./LICENSE). Bundled third-party code and assets keep their own licences: see [docs/TOOLCHAINS.md](./docs/TOOLCHAINS.md) and the licence files beside them (for example [assets/fonts/src/LICENSE.txt](./assets/fonts/src/LICENSE.txt)).
