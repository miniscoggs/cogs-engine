# Testing Cogs by hand

How to build and run both apps, the Foundation 1 playground and the Cog Catcher demo, on Windows and in Chrome, and what you should see and hear. Every command runs from the repo root in a plain PowerShell (no Developer Prompt and no `emsdk_env` needed; the scripts find Visual Studio and `C:\emsdk` themselves).

## One command proves the local build

```
python tools/verify.py --full
```

It configures, builds and tests all four Windows and web presets (`windows-msvc-debug`, `windows-msvc-release`, `web-debug`, `web-release`), runs every unit and GPU test (GPU tests draw on WARP, the CPU adapter, and assert on pixels), runs the playground and the demo several times and checks what they report, checks no Dear ImGui code is in the release builds and no hot reload code (nor, without the `ui` module, Clay layout code) is in a release scripted app, lints the GitHub workflows, plays the scripted `f1_smoke` scene and the demo's scripted runs, and plays the demo in headless Microsoft Edge (skipped, with a printed line, when Edge is not installed). It ends with `verify: ok (...)` and exit code 0. With dependencies already downloaded into `.cache/` it takes several minutes from empty build folders (a fresh clone's first run downloads them as well).

`npm ci` runs first when `node_modules` does not match `package-lock.json`, then the script typecheck, lint and the lint rules' own tests. Shorter loops while working: `python tools/verify.py` (native debug and `web-debug`), `--quick` (native debug only), `--preset <name>` (one preset).

The first configure downloads the pinned Dawn package, so it needs a network connection. A local Dawn build in `.cache/dawn/local` (`python tools/dawn/build.py`) is used instead when present.

## Running Cog Catcher (the demo)

Cog Catcher is a scripted game: its rules, view and control are TypeScript in `apps/demo/src`, built into a Lua bundle by `verify.py`.

On Windows, after a verify run, start `build\windows-msvc-debug\apps\demo\demo.exe` (or `windows-msvc-release`) from this checkout. It takes the playground's flags (`--frames N --exit`, `--software`, `--capture <file.png>`, `--overlay`, `--simulate <file>`, `--size WxH`), plus `--display-scale S` and `--safe-area L,T,R,B` to try another display's scale and safe area and `--storage <folder>` to keep its files there and not in your own `Cogs/cog-catcher` folder, and prints a JSON summary last. A debug build stops at a script error and shows it in a panel; `--no-error-pause` has it recover by itself, as a release build does.

In Chrome:

```
python tools/verify.py --preset web-debug
cd build/web-debug/apps/demo
python -m http.server 8000
```

Open <http://localhost:8000/demo.html>. The page is titled Cog Catcher and fills the window.

## What to check in the demo

1. **Splash.** The title fades in over a turning cog with "Press Space to start" (it names the button on a controller, and says "Tap to start" on touch). Nothing falls until you confirm (Space, Enter, or a click or tap); it also moves on by itself after a moment.
2. **Gameplay by keyboard.** Cogs fall in five lanes. **Left** and **Right** (**A** and **D** with the WASD preset) slide the catcher one lane; catching raises the score at top left, a miss costs a life. Play on until the lives run out and a "Game over" panel appears; Space starts one new game.
3. **Gameplay by touch or mouse.** Click or tap a lane: the catcher goes to that lane. On a phone in Chrome a tap on the pause button opens the pause overlay without also moving the catcher. (Touch has only been exercised by unit tests; see below.)
4. **Pausing.** **P** or **Escape**, or the pause button, shows the pause menu and every cog stops mid-fall. Resume, or the same key again, carries on exactly where it was. Switching to another browser tab pauses too and resumes when you return.
5. **Settings and controls.** Open Settings from the main menu or the pause menu; Back returns to whichever it was. Volume is heard at once, UI scale takes effect when the slider is let go, and Fullscreen shows only where there is one. On the Controls page pick another preset, press a cell and then a new key or controller button (Escape or the east button cancels), and check that a binding already in use swaps, the preset reads Custom, the pause hints follow, and everything is still so after closing and starting again.
6. **Hot reload (Windows, debug).** Run `python tools/dev.py demo` and confirm into gameplay (the splash moves on by itself after two seconds, too soon to edit it). Let the score reach at least 1, then open `apps/demo/src/view/gameplay.ts`, change `` `Score ${tostring(score)}` `` to `` `Points ${tostring(score)}` `` and save. Within a second the label at top left changes in the running window with no restart, and the game keeps its score, lives and cog positions. Close the window; the watcher stops with it.
7. **A deliberate syntax error.** With `tools/dev.py demo` running, delete a closing bracket in `splash.ts` and save. The watcher prints the TypeScript error, the window keeps running the old version, and the next good save (put the bracket back) reloads.
8. **The headless tests.** `ctest --preset windows-msvc-debug --output-on-failure` runs the engine's tests, then the demo's rules, bot and settings page tests (`demo_script_tests`) in Lua on `cogs_headless`, and the fixture game's saved replay (`game_fixture_replay`), which must reach the same final-state hash. Each prints `FAIL <file.ts:line>` lines on failure. To run one by hand: `build\windows-msvc-debug\apps\headless\cogs_headless.exe test build\windows-msvc-debug\scripts\demo_script_tests\demo_script_tests.lua`.

## Running the playground on Windows

After a verify run the playground is at `build\windows-msvc-debug\apps\playground\playground.exe` (and `windows-msvc-release`). Double-click it or run it from a shell to see its report on quit. It reads `assets\` from the source tree, so run it from this checkout.

| Flag | What it does |
| --- | --- |
| `--frames N --exit` | quits with exit code 0 after N frames |
| `--software` | renders on WARP (the CPU) instead of the GPU |
| `--capture <file.png>` | writes the last frame as a PNG on quit |
| `--overlay` | starts with the debug overlay shown (debug builds) |
| `--scene f1_smoke` | picks a scene; `f1_smoke` is the default, and `clear`, `triangle`, `placeholder` and `text_sizes` are small scenes for documentation screenshots |
| `--simulate <file>` | plays an input script, eg `tests\fixtures\f1_smoke.sim` |
| `--size WxH` | opens the window at that size, eg `1600x900` |

Example: `build\windows-msvc-debug\apps\playground\playground.exe --overlay --capture build\mine.png`.

## Running the playground in Chrome

```
python tools/verify.py --preset web-debug
cd build/web-debug/apps/playground
python -m http.server 8000
```

Open <http://localhost:8000/playground.html> in Chrome (WebGPU needs `localhost` or HTTPS, so opening the file directly does not work). Use `web-release` the same way for the release build. Click the page once before testing keys and sound: the browser keeps audio suspended until a first click or key. Stop the server with Ctrl+C.

## What to check in the playground, feature by feature

The `f1_smoke` scene opens a 1280x720 window titled "Cogs playground".

1. **Clear colour.** The scene keeps 16:9 and is letterboxed. Drag the window narrower or taller: the bars beside or above the scene show the clear colour, which drifts smoothly round the colour wheel every 6 seconds. A colour that stops changing means the loop has frozen.
2. **Background sprite.** A dark blue-to-grey dusk gradient with a faint grid fills the 16:9 area.
3. **Sprites and layers.** 50 brass cogs orbit the centre on three rings, each cog spinning as it goes. Inner ring: small and darkest, clockwise. Middle ring: medium, anticlockwise. Outer ring: largest and brightest, slow, clockwise. Where rings overlap, the brighter, larger cogs are always drawn on top. Press **P** to pause the orbits and again to resume (the tick count keeps running). Motion is smooth, not stepped, because frames interpolate between 60 Hz ticks.
4. **MSDF text at two sizes.** Top left reads `Cogs · tick N` in white over a soft drop shadow, with N counting up 60 per second. The text scales with the window: shrink the window to a few hundred pixels wide, then maximise it. At both sizes the letter edges should stay crisp, with no blur or blocky stair-steps, and the middle dot should be a dot, not a box.
5. **Sound.** **Space** or **Enter** plays a short click; **Backspace** plays a short chime. On a touch screen a tap also plays the click. In Chrome, the first key press after the page's first click should be heard (at worst only the very first is lost).
6. **Pointer moves a cog.** Left-click anywhere in the scene: the cog nearest the pointer jumps to sit under it and carries on orbiting the centre at that new distance. Clicking near the centre gives a cog a tiny orbit.
7. **Debug overlay (debug builds only).** **F1** toggles a panel at the top right: the adapter's name, frame time and fps, a graph of the last 240 frame times, ticks this frame and dropped time, the scene's `3 draw calls` and about 75 sprites (background, 50 cogs and the text's glyphs, shadow included) and memory now/peak per category. Release builds ignore F1. In Chrome, F1 may open the browser's help instead (not yet checked).
8. **Escape quits.** The window closes and, from a shell, the playground prints its report: the confirm count, `texture sprites/cog ready 128x128`, `font fonts/inter ready`, both sounds ready, `audio wasapi, N sounds played`, `last frame 3 draw calls`, memory by category and, last, one JSON line. No `WebGPU errors` line should appear. Closing the window does the same. In Chrome, Escape stops the loop and the report goes to the DevTools console.

## The scripted smoke runs and their captures

`python tools/verify.py --full` ends by running `python tools/tests/smoke.py` and `python tools/tests/web_smoke.py`. You can run them on their own once `windows-msvc-debug` (and `web-debug`) are built. All play an input script with no one at the keyboard.

- **f1_smoke:** `tests/fixtures/f1_smoke.sim` (a confirm at frame 60, a click at window pixel 640,400 at frame 90) for 180 frames on WARP with silent audio. It fails unless exactly one sound played, one cog moved and nothing reported a GPU error. `build/f1_smoke.png` is its last frame: the grid background, the three rings of cogs, `Cogs · tick 177`-ish in the top left, and one small cog just below and left of the centre. `build/f1_smoke.log` is the full output, JSON summary last.
- **demo:** `tests/fixtures/demo.sim` four times, stopping on the splash, during the pause, back in gameplay and, 1,440 frames in (about 25 s), after a game over and a restart, each writing `build/demo_<shot>.png` and `.log`. Each must end on its expected scene stack with no script or GPU errors and no tick run while paused. After resuming, the script presses confirm once a second, which starts a new game whenever one is over; the last run fails unless its log has the demo's `cog catcher: game over, score N` line and a `cog catcher: new game` line after it. The seed is random, so how many rounds it plays varies.
- **demo settings:** `demo_rebind.sim` sets the UI scale to 125% and rebinds pause to O and to the controller's north button, then uses both; `demo_relaunch.sim` starts again on the same files, where the scale must hold, P must do nothing and O must pause.
- **web demo:** `web_smoke.py` serves `build/web-debug/apps/demo`, opens it in headless Edge with `?args=--frames 360 --exit --simulate /input.sim&sim=demo.sim&report=1`, and checks the JSON summary the page posts back (360 frames, no errors, ended on gameplay, ticks run, paused for a while).
- **UI pictures:** `python tools/tests/ui_shots.py` is run by hand. It writes the widget gallery idle, hovered, pressed, focused and with its dialog open to `build/shots/`, at a phone's and a desktop's size. Nothing should be clipped, overlapping or off-centre.
- Each preset's plain capture smoke also leaves `build/<preset>/smoke/frame.png`, and the game that throws on request (`tests/errors`) one `errors_<run>.png` each: `errors_frames.png` is the message shown when the engine gives up, and a debug build's `errors_hold.png` the Error panel.

## Not yet tested

These cannot be checked on this machine; `docs/BRINGUP.md` lists exactly what to check first for each.

- **macOS native.** The `macos-*` presets, the Metal surface, Core Audio and Retina pixel density, and Lua and sol2 compiled by Apple Clang 14 with C++ exceptions on arm64 and x86_64.
- **CI.** `.github/workflows/ci.yml` and `dawn.yml` have only been linted; they first run once the repo is on GitHub, including the demo's smoke run and upload.
- **The downloaded Dawn.** Native builds use the local `.cache/dawn/local`; the release-download path in `cmake/cogs_dawn.cmake` waits for the Dawn workflow to publish packages and their hashes.
- **Touch on a real device.** A tap as `confirm` and as a pointer press is unit-tested only; on a phone or touch screen in Chrome check one tap moves the catcher to that lane, a tap on the pause button opens the pause overlay without also moving, a tap anywhere resumes and a tap after game over starts one new game.
- **Web audio and the overlay by ear and eye.** The overlay is built into `web-debug` but has not been drawn in a browser, and no sound has been heard on web yet.
- **Hot reload on macOS.** File polling and the watcher's shutdown have run on Windows only.
