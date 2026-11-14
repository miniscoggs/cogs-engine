# Testing Cogs by hand

How to build Foundation 1, run the playground on Windows and in Chrome, and what you should see and hear. Every command runs from the repo root in a plain PowerShell (no Developer Prompt and no `emsdk_env` needed; the scripts find Visual Studio and `C:\emsdk` themselves).

## One command proves the local build

```
python tools/verify.py --full
```

It configures, builds and tests all four Windows and web presets (`windows-msvc-debug`, `windows-msvc-release`, `web-debug`, `web-release`), runs every unit and GPU test (GPU tests draw on WARP, the CPU adapter, and assert on pixels), runs the playground several times and checks what it reports, checks no Dear ImGui code is in the release builds, lints the GitHub workflows and plays the scripted `f1_smoke` scene. It ends with `verify: ok (...)` and exit code 0. From empty build folders it took about 2 minutes on this machine, with dependencies already downloaded into `.cache/` (a fresh clone's first run downloads them as well).

Shorter loops while working: `python tools/verify.py` (native debug and `web-debug`), `--quick` (native debug only), `--preset <name>` (one preset).

The one prerequisite is the local Dawn build in `.cache/dawn/local`. If it is missing, configure stops with `Cogs: no Dawn found`; build it once with `python tools/dawn/build.py` (about 5 minutes).

## Running the playground on Windows

After a verify run the playground is at `build\windows-msvc-debug\apps\playground\playground.exe` (and `windows-msvc-release`). Double-click it or run it from a shell to see its report on quit. It reads `assets\` from the source tree, so run it from this checkout.

| Flag | What it does |
| --- | --- |
| `--frames N --exit` | quits with exit code 0 after N frames |
| `--software` | renders on WARP (the CPU) instead of the GPU |
| `--capture <file.png>` | writes the last frame as a PNG on quit |
| `--overlay` | starts with the debug overlay shown (debug builds) |
| `--scene f1_smoke` | picks a scene; `f1_smoke` is the default, and `clear`, `triangle`, `placeholder` and `text_sizes` are small scenes for the learning guide's screenshots |
| `--simulate <file>` | plays an input script, eg `tests\fixtures\f1_smoke.sim` |

Example: `build\windows-msvc-debug\apps\playground\playground.exe --overlay --capture build\mine.png`.

## Running the playground in Chrome

```
python tools/verify.py --preset web-debug
cd build/web-debug/apps/playground
python -m http.server 8000
```

Open <http://localhost:8000/playground.html> in Chrome (WebGPU needs `localhost` or HTTPS, so opening the file directly does not work). Use `web-release` the same way for the release build. Click the page once before testing keys and sound: the browser keeps audio suspended until a first click or key. Stop the server with Ctrl+C.

## What to check, feature by feature

The `f1_smoke` scene opens a 1280x720 window titled "Cogs playground".

1. **Clear colour.** The scene keeps 16:9 and is letterboxed. Drag the window narrower or taller: the bars beside or above the scene show the clear colour, which drifts smoothly round the colour wheel every 6 seconds. A colour that stops changing means the loop has frozen.
2. **Background sprite.** A dark blue-to-grey dusk gradient with a faint grid fills the 16:9 area.
3. **Sprites and layers.** 50 brass cogs orbit the centre on three rings, each cog spinning as it goes. Inner ring: small and darkest, clockwise. Middle ring: medium, anticlockwise. Outer ring: largest and brightest, slow, clockwise. Where rings overlap, the brighter, larger cogs are always drawn on top. Press **P** to pause the orbits and again to resume (the tick count keeps running). Motion is smooth, not stepped, because frames interpolate between 60 Hz ticks.
4. **MSDF text at two sizes.** Top left reads `Cogs · tick N` in white over a soft drop shadow, with N counting up 60 per second. The text scales with the window: shrink the window to a few hundred pixels wide, then maximise it. At both sizes the letter edges should stay crisp, with no blur or blocky stair-steps, and the middle dot should be a dot, not a box.
5. **Sound.** **Space** or **Enter** plays a short click; **Backspace** plays a short chime. On a touch screen a tap also plays the click. In Chrome, the first key press after the page's first click should be heard (at worst only the very first is lost).
6. **Pointer moves a cog.** Left-click anywhere in the scene: the cog nearest the pointer jumps to sit under it and carries on orbiting the centre at that new distance. Clicking near the centre gives a cog a tiny orbit.
7. **Debug overlay (debug builds only).** **F1** toggles a panel at the top right: the adapter's name, frame time and fps, a graph of the last 240 frame times, ticks this frame and dropped time, the scene's `3 draw calls` and about 75 sprites (background, 50 cogs and the text's glyphs, shadow included) and memory now/peak per category. Release builds ignore F1. In Chrome, F1 may open the browser's help instead (an open Phase 12 check).
8. **Escape quits.** The window closes and, from a shell, the playground prints its report: the confirm count, `texture sprites/cog ready 128x128`, `font fonts/inter ready`, both sounds ready, `audio wasapi, N sounds played`, `last frame 3 draw calls`, memory by category and, last, one JSON line. No `WebGPU errors` line should appear. Closing the window does the same. In Chrome, Escape stops the loop and the report goes to the DevTools console.

## The scripted smoke run and its capture

`python tools/verify.py --full` ends by running `python tools/tests/smoke.py`, which you can also run on its own once `windows-msvc-debug` is built. It plays `tests/fixtures/f1_smoke.sim` (a confirm at frame 60, a click at window pixel 640,400 at frame 90) for 180 frames on WARP with silent audio, and fails unless exactly one sound played, one cog moved and nothing reported a GPU error.

- `build/f1_smoke.png` is its last frame: the grid background, the three rings of cogs, `Cogs · tick 177`-ish in the top left, and one small cog sitting just below and left of the centre, the one the scripted click moved.
- `build/f1_smoke.log` is the playground's full output for that run, JSON summary last.
- Each preset's plain capture smoke also leaves `build/<preset>/smoke/frame.png`.

## Only testable in Phase 12

These cannot run on this machine yet; `docs/BRINGUP.md` lists exactly what to check first for each.

- **macOS native.** The `macos-*` presets, the Metal surface, Core Audio, and Retina pixel density have never been compiled or run.
- **CI.** `.github/workflows/ci.yml` and `dawn.yml` have only been linted; they first run once the repo is on GitHub.
- **The downloaded Dawn.** Native builds use the local `.cache/dawn/local`; the release-download path in `cmake/cogs_dawn.cmake` waits for the Dawn workflow to publish packages and their hashes.
- **Touch on a real device.** A tap as `confirm` and as a pointer press is unit-tested only; check it on a phone or touch screen in Chrome.
- **Web overlay and web audio by ear.** The overlay is built into `web-debug` but has not been drawn in a browser, and no sound has been heard on web yet; the steps above are the first check.
