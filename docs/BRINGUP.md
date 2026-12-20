# Bring-up checklist

Code and configuration that was written on Windows but only runs on macOS or in CI, so nobody has run it yet. Each line is one assumption to check first when those targets are brought up. Once a line has been checked, move it to Resolved with its result.

## macOS

- Dawn `chromium/8158` on macOS 12: the packaged universal library is built for 12.0, but Dawn's own `docs/support.md` at this revision says of Metal "macOS: supported on version 13.0+", so running it on macOS 12 is outside what Dawn states it supports. On the Mac, check first that the adapter request returns a Metal adapter and the playground draws. Use the package there: Xcode 14.2 may be too old to compile Dawn at this revision.

- `engine/core` (`app_main.h`) on macOS: `--frames N --exit` exits 0 (see Resolved). Still to check: closing the window quits, and a Finder launch's extra arguments (eg `-psn_...`) are only logged as ignored.
- `engine/render/src/surface_sdl.cpp` (macOS branch): the surface comes from `SDL_Metal_CreateView` and `SDL_Metal_GetLayer` passed to Dawn as `WGPUSurfaceSourceMetalLayer`, and `destroy_window_surface` calls `SDL_Metal_DestroyView` after releasing the surface. Never compiled. Check the playground clears its window, and that it still does after the window is resized or moved to a display with another scale factor.
- `engine/audio` on macOS: the Core Audio device opens and counts the sound (see Resolved). Still to check by ear: Space in the playground plays `click.wav` through the speakers.
- `engine/debug` on macOS and in Chrome: Dear ImGui v1.93.0 and ImPlot v1.1 have been compiled only by MSVC and Emscripten's Clang, `imgui_impl_sdl3` has run only at pixel density 1, and on web the overlay has been linked but never run. On the Mac (and a high-DPI browser) check `--overlay` shows a sharp panel at the top right with no `WebGPU errors` on quit, and that F1 toggles it; in Chrome also check F1 reaches the page rather than opening the browser's help.

## CI

- `engine/input/src/input.cpp` on macOS and in Chrome: pointer positions are SDL's window coordinates times `SDL_GetWindowPixelDensity` (mouse) or the normalised finger position times the window's pixel size (touch), checked only at density 1 on Windows. On a Retina Mac and a high-DPI browser, check a click moves a cog to exactly under the pointer. On a touch screen in Chrome, check one tap prints `confirm pressed 1 times` (the browser's compatibility mouse events must arrive as SDL's `SDL_TOUCH_MOUSEID` mouse, which `Input` drops, or not at all).
- `engine/audio` in Chrome: the web build opens SDL3's Emscripten audio driver, whose AudioContext the browser keeps suspended until the first user gesture, which SDL resumes it on. Nothing on web has played a sound yet (Node runs only the decode tests). Check in Chrome that the first Space or tap is heard (or at worst only the first is lost), that later ones play `click.wav`, that Backspace plays `confirmation_001.ogg`, and that the console shows no `cogs: audio:` line.
- `ci.yml` artifacts: the native playground mounts `assets/` by the absolute source path it was built at, so the uploaded `.exe` (with its DLLs) or macOS binary is for inspection and size, not for running elsewhere; the web artifact (`.html`, `.js`, `.wasm`, `.data`) is self-contained.
- `dawn.yml` release: check that a second dispatch at the same pins fails cleanly (the tag exists) rather than half-publishing.
- `engine/game` `ScriptedApp` backgrounding: `SDL_EVENT_WINDOW_MINIMIZED`, `WINDOW_HIDDEN` and `DID_ENTER_BACKGROUND` hold the clock's `background` pause reason and `WINDOW_RESTORED`, `WINDOW_SHOWN` and `DID_ENTER_FOREGROUND` lift it; none has been tried in a running app. Check that minimising on Windows, a browser tab going hidden and a mobile app going to the background send these, and that touch presses on the debug overlay's panel stay away from the game (the finger coordinates are scaled by the window's pixel size, which has only been reasoned about).
- `tools/dev.py` on macOS: the watcher stops when the app quits (see Resolved). Still to check: it also stops on Ctrl+C.
- `engine/dev` file polling on macOS: edits a few seconds apart are picked up (see Resolved). Still to check: two saves within the same second.
- `cogs_add_scripted_app` on web: `tests/scripted_app` links to an `.html` with Emscripten's default shell and the preloaded bundle and assets, but has not been opened in a browser.
- `apps/demo` on web: built with its own `shell.html` through `cogs_add_scripted_app`'s `SHELL` option, which has only been linked, not opened in a browser. Check the page is titled Cog Catcher and fills the window.
- `apps/demo` on a touch screen: a tap is both a `confirm` and a `pointerDown`, so the control code treats a second restart or resume from one tap as harmless (`apps/demo/src/control/input.ts`). Only mouse clicks have run. Check one tap moves the catcher to that lane, a tap on the pause button opens the pause overlay without also moving, a tap anywhere resumes, and a tap after game over starts one new game.
- `tools/tests/web_smoke.py`: plays the demo in headless Microsoft Edge on Windows (`msedge.exe` found in Program Files or on `PATH`, `taskkill` to stop it), and on other hosts `verify.py --full` skips it. The same page passes in headless Chrome on a Mac (see Resolved). Still to check: the page by eye in Chrome on the Mac, and that headless Edge on a CI runner gets an adapter (no CI job runs it yet).
- `apps/demo/shell.html` and `-sEXPORTED_RUNTIME_METHODS=FS`: the page's `?args=`, `?sim=` and `?report=1` query options only ran in headless Edge. Check they do nothing in a normal page load, and that the exported `FS` does not grow the release `.js` noticeably (`tools/report_sizes.py`).

## Resolved

- Dawn at deployment target 12.0: `macos-latest` (Apple Clang 21) built the universal Metal-only library in about 24 minutes without changes. Both slices record a minimum of macOS 12.0 and the install name `@rpath/libwebgpu_dawn.dylib`.
- Dawn packages: they lacked the licence notices that binary redistribution requires, because Dawn's install leaves them out; `tools/dawn/build.py` now adds `licenses/`. The Windows package includes `d3dcompiler_47.dll`, which the Windows SDK ships in its `Redist` folder.
- `dawn.yml` release job: its job-level `contents: write` was enough to publish, although the repository's default workflow permission is read-only.
- `tools/dawn/release.py toolchain`: printed MSVC 14 and Xcode 26 on the runners.
- `cmake/cogs_dawn.cmake` download: a clean Windows build fetched the release, checked its hash and passed `tools/verify.py`.
- `cogs_headless` on macOS: built and run by CTest (`cogs_add_script_tests`) only on Windows and under Node so far; it is a plain `main()` linking `cogs_script` and `cogs_core`, and its tests run from the repository root.
- macOS presets: `macos-debug` and `macos-release` configure, build and pass every test (10 of 10) as universal x86_64 and arm64 binaries with a minimum of macOS 12.0, on an Intel Mac (macOS 15.8, Apple Clang 17) and on `macos-latest` (Apple Silicon, Apple Clang 21). Apple Clang 14 has not been tried on either.
- `tools/verify.py` on macOS: `--full` passes all four `macos-*` and `web-*` presets in the shell's own environment, importing Emscripten with `emsdk_env.sh` under `bash`. `EMSDK` must be set; without it the run stops after the native presets, with a message that names only the Windows location.
- `cmake/cogs_warnings.cmake`: the engine, tests and apps compile under `-Wall -Wextra -Werror` with Apple Clang 17 and 21 without changes.
- `cmake/cogs_dawn.cmake` on macOS: the playground, the demo and the tests start from the build tree through the build rpath; no dylib copy was needed.
- `cmake/cogs_sdl.cmake` on macOS: SDL3 `release-3.4.20` builds universal with Cocoa video, Metal and the `coreaudio` and `dummy` audio drivers, and links its frameworks without help.
- `engine/core` (`app_main.h`) on macOS: the playground, the demo and the scripted fixture app run under SDL's callbacks and exit 0 from `--frames N --exit`.
- `engine/render/src/renderer.cpp` on Metal: `--software` fails with `no software adapter`, as expected. `verify.py` and `tools/tests/smoke.py` pass it on Windows only; on the Mac the smoke runs use the real adapter and the windowed `--capture` path writes a 1280x720 PNG.
- `engine/render/src/resources.cpp` and `shaders/` on Metal: the playground's sprite scene, the debug overlay and the demo draw on Intel UHD Graphics 630 and on the runner's Apple Paravirtual device with no WebGPU errors.
- `engine/assets/src/vfs.cpp` on macOS: the tests pass, the case-folded path included. Neither Mac has a case-sensitive volume.
- `engine/audio` on macOS: the tests pass, `stb_vorbis.c` compiles as C++, and the playground opens `coreaudio` and reports the scripted confirm as one sound played.
- Lua 5.4.9 as C++ and sol2 v3.5.0 on Apple Clang: both compile at deployment target 12.0 under the project's warnings, and the `macos-latest` job did not run short of memory.
- C++ exceptions on macOS: the script tests, the destructor-unwind and error-in-hook cases included, pass on x86_64 (the Intel Mac) and on arm64 (`macos-latest`). The demo's scripted smoke with a game over and restart has run on x86_64 only; the arm64 job plays the demo for 20 frames.
- `CMakePresets.json` on `windows-latest`: CMake identifies both the C and the C++ compiler as MSVC 19.52.
- `tools/verify.py` on Linux: the `web-debug` and `web-release` jobs pass on `ubuntu-latest` with `EMSDK` exported by the setup action.
- `engine/core/src/memory.cpp` and `tests/core/memory_test.cpp` on macOS: the SDL allocator case and the out-of-memory case pass on both Macs.
- `.github/actions/setup-cogs`: `actions/setup-node` installs Node 24 and restores npm's cache on a later run, `npm ci` and the script checks run under Git Bash on Windows, and emsdk's own Node 24.19.0 runs TypeScriptToLua in the web jobs.
- `cmake/cogs_scripts.cmake` on macOS and Linux: `node` is found and the script bundles build; the scripted fixture app and the demo load theirs natively, and the web demo loads its preloaded bundle in headless Chrome.
- `.github/workflows/ci.yml` and `dawn.yml`: both have run to success with the pinned action SHAs; none was rejected.
- Runner images: `windows-latest` has MSVC, the Windows SDK and WARP (`Microsoft Basic Render Driver`); `macos-latest` is Apple Silicon with Apple Clang 21; Python 3.13 and Ninja install as pinned; `bash` on Windows is Git Bash.
- `ci.yml` smoke runs on hosted runners: they pass without `SDL_AUDIO_DRIVER=dummy`. The Windows runner has no audio device, so the plain runs report `audio off` and draw on `Microsoft Basic Render Driver`; the macOS runner opens `coreaudio` and draws on Metal.
- `ci.yml` Emscripten: emsdk's default branch still offers the pinned version and installs it.
- `ci.yml` caches: on Windows, macOS and Linux a later run restores `.cache/cpm`, `.cache/dawn` and npm's cache and saves nothing new.
- `tools/dev.py` on macOS: it builds `macos-debug`, the running demo reloads about a second after an edit, a syntax error prints the TypeScript error and copies no bundle, the next good save reloads, and the watcher stops when the app quits. `tstl --watch` prints six type errors on its first pass and none on the next.
- `engine/dev` file polling on macOS: edits a few seconds apart on APFS are each picked up.
- The web demo in Chrome on a Mac: `demo.html?args=...&sim=demo.sim&report=1` passes `web_smoke.py`'s checks in headless Chrome for `web-debug` and `web-release` (360 frames, no script or GPU errors, ended on gameplay), run through a local wrapper since the script itself only starts Edge.
