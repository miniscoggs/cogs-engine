# Bring-up checklist

Code and configuration that was written on Windows but only runs on macOS or in CI, so nobody has run it yet. Each line is one assumption to check first when those targets are brought up. Once a line has been checked, move it to Resolved with its result.

## macOS

- Dawn `chromium/8158` on macOS 12: the packaged universal library is built for 12.0, but Dawn's own `docs/support.md` at this revision says of Metal "macOS: supported on version 13.0+", so running it on macOS 12 is outside what Dawn states it supports. On the Mac, check first that the adapter request returns a Metal adapter and the playground draws. Use the package there: Xcode 14.2 may be too old to compile Dawn at this revision.

- `engine/core` (`app_main.h`) on macOS: still to check that a Finder launch's extra arguments (eg `-psn_...`) are only logged as ignored. Exiting and closing the window are in Resolved.
- `engine/render/src/surface_sdl.cpp` (macOS branch): the window draws and keeps drawing through resizes (see Resolved). Still to check: moving it to a display with another scale factor; the Mac it ran on has only its built-in display.
- `engine/debug` at a pixel density above 1 and in Chrome: `imgui_impl_sdl3` has run only at pixel density 1 (the Mac's window is at density 1 too; see the `input.cpp` line), and on web the overlay has been linked but not confirmed drawn. In Chrome check `--overlay` or F1 shows a sharp panel, and that F1 reaches the page rather than opening the browser's help.

## CI

- `engine/input/src/input.cpp` at a pixel density above 1: pointer positions are SDL's window coordinates times `SDL_GetWindowPixelDensity` (mouse) or the normalised finger position times the window's pixel size (touch). A click lands exactly under the pointer on a Retina Mac (see Resolved), but no window asks for `SDL_WINDOW_HIGH_PIXEL_DENSITY`, so the window there is 1280x720 pixels at density 1 and the scaling has still only run at 1. Check it once a window is created at a higher density. On a touch screen in Chrome, check one tap prints `confirm pressed 1 times` in the playground (the browser's compatibility mouse events must arrive as SDL's `SDL_TOUCH_MOUSEID` mouse, which `Input` drops, or not at all).
- `engine/audio` in Chrome: sound is heard (see Resolved). Still to check: the console shows no `cogs: audio:` line.
- `ci.yml` artifacts: the native playground mounts `assets/` by the absolute source path it was built at, so the uploaded `.exe` (with its DLLs) or macOS binary is for inspection and size, not for running elsewhere; the web artifact (`.html`, `.js`, `.wasm`, `.data`) is self-contained.
- `dawn.yml` release: check that a second dispatch at the same pins fails cleanly (the tag exists) rather than half-publishing.
- `engine/game` `ScriptedApp` backgrounding: minimising on a Mac and a hidden browser tab pause and resume the game (see Resolved). Still to check: minimising on Windows, a mobile app going to the background, and that touch presses on the debug overlay's panel stay away from the game (the finger coordinates are scaled by the window's pixel size, which has only been reasoned about).
- `cogs_add_scripted_app` on web: `tests/scripted_app` links to an `.html` with Emscripten's default shell and the preloaded bundle and assets, but has not been opened in a browser.
- `apps/demo` on a real touch device: the four tap checks pass in Chrome with touch input (see Resolved), but it was not recorded whether that was a phone or DevTools' device emulation. Repeat them on a phone if it was emulation.
- `tools/tests/web_smoke.py`: plays the demo in headless Microsoft Edge on Windows (`msedge.exe` found in Program Files or on `PATH`, `taskkill` to stop it), and on other hosts `verify.py --full` skips it. Still to check: headless Edge on a CI runner gets an adapter (no CI job runs it yet).
- `apps/demo/shell.html` and `-sEXPORTED_RUNTIME_METHODS=FS`: check that the exported `FS` does not grow the release `.js` noticeably (`tools/report_sizes.py`). A normal page load is in Resolved.
- `engine/game` `ScriptedApp::update_metrics`: the display scale is `SDL_GetWindowDisplayScale`, and the safe area is `SDL_GetWindowSafeArea` in window points times `SDL_GetWindowPixelDensity`; only density 1 with no insets has run, the rest through `--display-scale` and `--safe-area`. On a Retina Mac and a high-DPI browser, check the exit report's `screen_width` and `screen_height` are the window's size in points, and on a notched phone or Mac fullscreen that the insets match the notch.
- `engine/input` with real controllers: only simulated pads and SDL's virtual one have run. With an Xbox, a PlayStation and a Switch pad on Windows and on the Mac, check every button and stick direction drives its action, a resting stick neither fires nor switches the device used last, and labels match the pad (`Cross`, not `A`). Labels come from `SDL_GetGamepadButtonLabel`, which covers the face buttons only; the rest have Cogs' own names.
- Hot-plugging: check a pad connected before launch and one connected while running both work, that unplugging one while a button is held releases the action, and that a wireless pad going to sleep counts as unplugged.
- `cmake/cogs_sdl.cmake` on macOS: `SDL_JOYSTICK` and `SDL_HIDAPI` have only been built by MSVC. Check they compile with Apple Clang 14 with `SDL_HAPTIC` and `SDL_SENSOR` off, link IOKit, GameController and CoreHaptics without help, and that macOS asks for no input-monitoring permission.
- The web Gamepad API: the web build compiles SDL's Emscripten joystick driver (HIDAPI off), which has never seen a pad. A browser shows a pad only after a button is pressed on it with the page in focus: check that press connects it in Chrome and Edge, and that buttons and sticks map the same as natively.
- `engine/view/src/ui_router.cpp` on a touch screen: only simulated fingers have pressed UI nodes. Check that a tap on a button does not also fire the game's `touch` actions, that a system gesture taking the finger (`SDL_EVENT_FINGER_CANCELED`) clicks nothing, and that no button stays hovered after a touch.
- `input.capture` and `input.label` with real devices: only simulated presses have been captured. Check that capturing on a real pad takes a stick push or a trigger once, not twice, and that key labels follow the layout (eg AZERTY) natively and in a browser.
- `engine/storage` on macOS: files have only been written on Windows and in Emscripten's memory. Check `tests/storage/storage_test.cpp` passes (renaming over an existing file, and `SDL_FlushIO` before it), and that a game run without `--storage` keeps its files in `~/Library/Application Support/Cogs/<id>/`.
- `engine/storage/web/storage_pre.js`: loading, storing and the 5 s timeout have only run in headless Edge, on scratch files. In Chrome and Safari, check a file written in one visit is there after a reload and after closing the tab straight after the write, that a private window still starts the game, and what two tabs of one game do (the last to store should win).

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
- By hand on an Intel Mac with a Retina display, native debug build: closing the playground's window or pressing Escape quits with the report and no `WebGPU errors` line; the scene stays 16:9 and the text crisp through resizing; Space or Enter plays `click.wav` and Backspace the chime through the speakers; F1 toggles a sharp overlay; a click puts the nearest cog exactly under the pointer.
- `ScriptedApp` backgrounding on a Mac and in Chrome: minimising the demo's window and restoring it leaves the cogs where they were, and a hidden browser tab pauses the game until it is shown again.
- `tools/dev.py` and `engine/dev` file polling on macOS, by hand: a reload keeps the game's score, lives and cog positions, two saves within the same second end on the last save, and Ctrl+C stops the watcher.
- `apps/demo` on web: in Chrome on a Mac the page is titled Cog Catcher, fills the window and plays with keys, mouse and sound, and a plain page load without the `?args=`, `?sim=` and `?report=1` options starts on the splash as normal.
- `engine/audio` in Chrome: after the page's first click the playground's click and chime and the demo's sounds are heard.
- The playground in Chrome on a Mac: a click puts the nearest cog exactly under the pointer and the scene resizes with the window.
- `apps/demo` with touch input in Chrome: one tap moves the catcher to that lane, a tap on the pause button opens the pause overlay without also moving, a tap anywhere resumes, and a tap after game over starts exactly one new game.
- `shaders/box.wgsl` on Metal and in a browser: its pixels are tested only through D3D12 on WARP; it uses no derivatives and ten vertex attributes in one buffer, within the WebGPU default limits.
