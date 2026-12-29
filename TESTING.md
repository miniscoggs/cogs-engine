# Testing Cogs by hand

How to build and run the apps, the Cog Catcher demo, the widget gallery and the playground, on Windows and in Chrome, what to try by mouse, keyboard, controller and touch, and what you should see and hear. Every command runs from the repo root in a plain PowerShell (no Developer Prompt and no `emsdk_env` needed; the scripts find Visual Studio and `C:\emsdk` themselves).

## One command proves the local build

```
python tools/verify.py --full
```

It configures, builds and tests all six Windows and web presets (`windows-msvc-` and `web-`, each `debug`, `diagnostic` and `release`), runs every unit and GPU test (GPU tests draw on WARP, the CPU adapter, and assert on pixels), runs the playground and the demo several times and checks what they report, checks no release app contains debug code, no release demo page has the test hooks and no release app without the `ui` module contains Clay layout code, lints the GitHub workflows, builds a small project outside the repository that adds the engine and runs it (natively only), builds the same game with an empty cache and no git on `PATH` while a second configure shares that cache (`python tools/tests/no_git_check.py`, which downloads every dependency again), plays the scripted `f1_smoke` scene and the demo's scripted runs, plays the demo in a headless browser (skipped, with a printed line, when it finds none) and rehearses a game that fetches the engine (see [Engine 0.0.1](#engine-001)). It ends with `verify: ok (...)` and exit code 0. With dependencies already downloaded into `.cache/` it takes several minutes from empty build folders (a fresh clone's first run downloads them as well).

The files that state the engine's version are compared first. `npm ci` runs next when `node_modules` does not match `package-lock.json`, then the script typecheck, lint, the lint rules' own tests, the release checks' own test and the check that the links of `README.md` and `docs/` lead somewhere and that the code they quote is current (`python tools/tests/check_docs.py`). Shorter loops while working: `python tools/verify.py` (native debug and `web-debug`), `--quick` (native debug only), `--preset <name>` (one preset; a release one runs the release checks, and builds the debug app they need as a control).

The first configure downloads the pinned Dawn package, so it needs a network connection. A local Dawn build in `.cache/dawn/local` (`python tools/dawn/build.py`) is used instead when present, unless `COGS_CACHE_DIR` names another folder: then set `COGS_DAWN_LOCAL_DIR`.

## Running Cog Catcher (the demo)

Cog Catcher is a scripted game: its rules, view and control are TypeScript in `apps/demo/src`, built into a Lua bundle by `verify.py`.

On Windows, after a verify run, start `build\windows-msvc-debug\apps\demo\demo.exe` from this checkout, or the release build, `build\windows-msvc-release\dist\demo\demo.exe`, from anywhere: its folder can be copied to another place. It takes the playground's flags (`--frames N --exit`, `--software`, `--capture <file.png>`, `--overlay`, `--simulate <file>`, `--size WxH`), plus `--display-scale S` and `--safe-area L,T,R,B` to try another display's scale and safe area and `--storage <folder>` to keep its files there and not in your own `Cogs/cog-catcher` folder, and prints a JSON summary last. A debug build stops at a script error and shows it in a panel; `--no-error-pause` has it recover by itself, as a release build does.

In Chrome:

```
python tools/verify.py --preset web-debug
cd build/web-debug/apps/demo
python -m http.server 8000
```

Open <http://localhost:8000/demo.html>. The page is titled Cog Catcher and fills the window.

## What to check in the demo

The whole flow is splash, menu, Settings, Controls, back, back, Play, the pause menu, Quit to menu. Walk it once with each kind of input and on each target you have. The "ring" below is the white focus outline, shown only while keys or a controller are in use.

### By mouse

1. **Splash.** The title fades in over a turning cog. A click moves on; so does waiting a moment.
2. **Menu.** Buttons lighten under the pointer and darken while held. Releasing outside a button does nothing. Quit is offered natively and not on web.
3. **Settings and Controls.** Drag the sliders (volume is heard at once; UI scale takes effect when let go), click the Fullscreen switch, open Controls, click a cell and then press Escape or click Cancel. Back returns one page at a time.
4. **Play.** Click a lane and the catcher goes there. The pause button at top right opens the pause menu without also moving the catcher.
5. **Pause menu.** Every cog is frozen mid-fall while the cog in the menu turns. Resume carries on; Settings and Back return to this menu; Quit to menu goes to the main menu, and Play there carries the same game on.
6. **Game over.** Let the lives run out: the panel shows the score, and Play again or Space starts one new game. The main menu then shows the best score.

### By keyboard

1. Space or Enter leaves the splash. Play has the ring.
2. **Up** and **Down** move the ring, holding one repeats after a moment, **Enter** or **Space** presses, **Escape** goes back a page (and cancels a capture).
3. On a slider, **Left** and **Right** step it and **Up** and **Down** leave it.
4. In play, **Left** and **Right** (**A** and **D** with the WASD preset) slide the catcher one lane; catching raises the score at top left, a miss costs a life. **P** or **Escape** opens and closes the pause menu.
5. The hints ("Press P to pause") name the key bound now.

### By controller

1. Press any button: the ring and the button names of your pad appear. The south button leaves the splash and presses; east goes back and cancels.
2. The d-pad and the left stick move the ring, step sliders and, in play, move the catcher. A resting stick must do nothing.
3. **Start** opens and closes the pause menu.
4. Unplug the pad during play: the pause menu opens. Plug it back in and press a button: it works again.
5. Check the hints and the Controls page name your pad's own buttons (eg Cross, not A, on a PlayStation pad).

### By touch

On a phone or a touch screen in Chrome, which has only been simulated here:

1. The splash says "Tap to start", and no key hints or focus ring show anywhere.
2. Every button, slider and switch answers one tap or drag, and none stays lit afterwards.
3. A tap on a lane moves the catcher; a tap on the pause button opens the menu without also moving it.
4. Every page fits, with Back reachable on the Controls page, in both orientations, and nothing sits under a notch or home bar.

### Settings and Controls checks

1. Set volume to 30%, UI scale to 125% and Fullscreen on. Each takes effect as described above, and the pages still fit.
2. On Controls, step each device's preset with `<` and `>`; the cells change.
3. Click a Pause cell and press **O** (or, for the controller, the north button). The preset reads Custom, the pause hints follow, and the old key no longer pauses.
4. Bind Move left to the key Move right uses: the two swap.
5. Reset Keyboard and Reset Controller go back to the first preset.

### Seeing that things are kept

1. Change the UI scale, a binding and get a score above 0 through to game over.
2. Close the window, start the demo again: the scale, the binding and the best score are all as you left them. Do the same again but end the process instead (`Stop-Process -Name demo`) a second after the change: nothing is lost.
3. In Chrome, reload the page: the same three are kept. Then close the tab straight after a change and open it again.
4. The files are in `$env:APPDATA\Cogs\cog-catcher` (`settings.json`, `progress.json` and their `.bak` copies), or the folder `--storage` names. `progress.json.bak` is the save before the last one, so it only exists once you have beaten your best score at least once. Put rubbish in `progress.json` and start the demo: the best score before your last one comes back from `progress.json.bak` (0 with no backup yet) and the damaged file is kept as `progress.json.corrupt`. In Chrome they are in IndexedDB (DevTools, Application).

### The error fixture

`build\windows-msvc-debug\tests\errors\errors.exe --storage build\errors-by-hand` is a game that throws on request. It shows one green box. Press **Up**: a UI handler throws, the game pauses and an Error panel shows the message, the TypeScript file and line and what was running; Resume carries on. **F** makes the rules throw, **P** the view's render, and **B** every frame from then on. With `--no-error-pause` (and always in a release build) there is no panel: the engine recovers on its own, climbing one step for each further error within 5 seconds, and after **B** ends on a plain "something went wrong" screen that any key or tap closes.

### Developer checks

1. **Hot reload (Windows, debug).** Run `python tools/dev.py demo` and confirm into gameplay. Let the score reach at least 1, then change the words the score is shown with in `apps/demo/src/view/strings.ts` and save. Within a second the label at top left changes with no restart, keeping score, lives and cog positions. Close the window; the watcher stops with it.
2. **A deliberate syntax error.** With `tools/dev.py demo` running, delete a closing bracket in `splash.tsx` and save. The watcher prints the TypeScript error, the window keeps running the old version, and the next good save reloads.
3. **The headless tests.** `ctest --preset windows-msvc-debug --output-on-failure` runs the engine's tests, then the demo's rules, bot and screen tests (`demo_rules`) in Lua on `cogs_headless`, and the fixture game's saved replay (`game_fixture_replay`). Each prints `FAIL <file.ts:line>` lines on failure.

## The widget gallery

`build\windows-msvc-debug\tests\ui_gallery\ui_gallery.exe --storage build\gallery-by-hand` shows every widget on two pages. Try each with the mouse, keys and a controller: idle, hovered, pressed, focused and disabled must all look different, the dialog must keep the focus inside it and close on Escape or a press outside, and the slider and switch must work each way.

## Running the playground on Windows

After a verify run the playground is at `build\windows-msvc-debug\apps\playground\playground.exe` (and `windows-msvc-release`). Double-click it or run it from a shell to see its report on quit. It reads `assets\` and `packages\engine\assets\` from the source tree, so run it from this checkout.

| Flag | What it does |
| --- | --- |
| `--frames N --exit` | quits with exit code 0 after N frames |
| `--software` | renders on WARP (the CPU) instead of the GPU |
| `--capture <file.png>` | writes the last frame as a PNG on quit |
| `--overlay` | starts with the debug overlay shown (debug builds); the same as `+show perf` |
| `+<command>` | runs a console command at the start, up to the next argument starting with `+` or `--` (debug builds), eg `+list` |
| `--scene f1_smoke` | picks a scene; `f1_smoke` is the default, and `clear`, `triangle`, `placeholder` and `text_sizes` are small scenes for documentation screenshots |
| `--simulate <file>` | plays an input script, eg `tests\fixtures\f1_smoke.sim` |
| `--frame-ms <n>` | advances the game by n milliseconds every frame instead of the real time it took, so a scripted run ticks the same on any machine |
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
8. **Debug console (debug builds only).** The grave key (left of 1) drops a console over the top 40% of the window, and no `` ` `` appears in its line. Type `sh`, press **Tab** and the line becomes `show `; **Tab** again goes through the displays, listed under it. **Enter** runs the line, **Up** brings it back. **Space** and **P** do nothing to the scene while it is open. Type `bind F5 version`, close it with the grave key and press **F5**: the next time it is open it shows the version. The demo remembers lines and binds between runs, the playground does not.
9. **Escape quits.** The window closes and, from a shell, the playground prints its report: the confirm count, `texture sprites/cog ready 128x128`, `font fonts/inter ready`, both sounds ready, `audio wasapi, N sounds played`, `last frame 3 draw calls`, memory by category and, last, one JSON line. No `WebGPU errors` line should appear. Closing the window does the same. In Chrome, Escape stops the loop and the report goes to the DevTools console.

## Debug tools

A debug build has a console and debug windows; a diagnostic build (`windows-msvc-diagnostic`), which is optimised, has them without whatever changes a game (`pause`, `set`, `timeline`, the buttons of `cogs` and so on); a release build has none of them. Try them in `build\windows-msvc-debug\apps\demo\demo.exe --storage build\demo-by-hand`, during a game. [README.md](./README.md#debug-console) says what each command and window does in full.

### The console

The grave key (left of 1) opens it across the top of the window and closes it again; no `` ` `` appears in its line, and while it is open no key reaches the game (**P** does not pause). **Tab** completes the command and then each argument, **Enter** runs the line, **Up** and **Down** walk the history, which is still there after a restart.

| Type | What to expect |
| --- | --- |
| `list`, `help spawn` | every command; how to use one |
| `version` | the engine's version |
| `stat fps`, `stat memory` | a small readout along the bottom; the same again turns it off |
| `bind F5 toggle log`, then `bind`, `unbind F5` | with the console closed, F5 shows and hides the log |
| `clear` | empties the console |
| `pause`, `step`, `step 10` | the cogs freeze, then move by one tick and by ten |
| `timescale 0.25`, `timescale 1`, `resume` | slow motion, normal speed, play |
| `spawn 1`, `remove <Tab>` | a cog appears in the middle lane; Tab offers the cogs in play |
| `score 50`, `lives 1` | the labels at the top change |
| `set cogs.0.lane 2` | that cog jumps lane (Tab completes the path) |
| `goto settings`, `goto game` | the screen changes, the game carried over |
| `rewind 3` | the game goes back three seconds and stays paused |
| `report` | prints the path of the file saved |

A line that does not parse prints the command's usage and does nothing. Commands can be given at launch too, eg `demo.exe +show perf +stat fps`.

### The windows

`show <name>` opens one, `hide <name>` or its close box shuts it, `toggle <name>` does either.

| Name | What to check |
| --- | --- |
| `perf` (also **F1**) | frame times moving, the tick count, draw calls, memory, who holds the clock |
| `view` | two trees of nodes; with its checkbox ticked, a click on a cog selects and outlines it and does not move the catcher |
| `assets` | the textures, fonts and sounds of each scope, all ready |
| `state` | the game's state as a tree; drag `score` or type in `phase` and the game follows |
| `log` | actions and events as they happen; type in the filter to narrow them |
| `timeline` | drag the slider and the cogs move back and forth, the keys ignored; **Back to live** returns, **Resume from here** plays on from there |
| `cogs` | Cog Catcher's own: the cogs in play |

### Reports and replays

1. Play a little, then type `report`. The file is under `build\demo-by-hand\reports\`.
2. `demo.exe --replay <file> --storage build\demo-replay`: the game plays itself with your input shut out, pauses, and logs `replay finished: state matches`.
3. `build\windows-msvc-debug\apps\headless\cogs_headless.exe replay build\windows-msvc-debug\scripts\demo_debug_report\demo_debug_report.lua <file>` does the same without a window.
4. In the errors game (see [The error fixture](#the-error-fixture)), press **F**: a report is saved by itself, and the panel's **Save report** button saves another.

### Carrying on after a rebuild

Play into a game, close the window, rebuild (`python tools/verify.py --quick`) and start the demo with `--resume`: the same screen, score, lives and cogs. Without the flag it starts at the splash.

### On the web

Serve `web-debug` as in [Running Cog Catcher](#running-cog-catcher-the-demo) and check:

1. The console opens, takes typing and completes with Tab without the page's focus moving.
2. `report` saves a file through the browser's download, and so does the panel's button.
3. Play, switch to another tab and back, then reload with `?args=--resume`: the game carries on.
4. `?args=%2Bshow%20perf` opens with the performance window shown.

### What still needs a person

Typing on a real keyboard (the grave key on your layout, dead keys included), dragging the `state` controls and the `timeline` slider, the web download, and all of it on the Mac. `docs/BRINGUP.md` has the details.

`python tools/tests/ui_shots.py --debug` writes a picture of each window to `build/shots/`.

## Debug behind a flag

`build\windows-msvc-debug\tests\debug_tools\debug_flag_app.exe --storage build\flag-by-hand` is a game whose debug is off until asked for, as in a release build with `debug = "flag"`. F1 and the grave key open nothing, and each logs `fixture: actionPressed probe`, as the game gets them. Start it again with `--debug`: F1 shows the performance window, the grave key opens the console, and neither is logged.

## The scripted runs and pictures

`python tools/verify.py --full` ends by running `python tools/tests/smoke.py` and `python tools/tests/web_smoke.py`. You can run them on their own once `windows-msvc-debug` (and `web-debug`) are built. All play an input script with no one at the keyboard.

- **f1_smoke:** `tests/fixtures/f1_smoke.sim` for 180 frames on WARP with silent audio. It fails unless exactly one sound played, one cog moved and nothing reported a GPU error. `build/f1_smoke.png` is its last frame and `build/f1_smoke.log` the full output.
- **demo:** each run writes `build/demo_<run>.png` and `.log` and must end on its expected scene stack with no script or GPU errors and no tick run while paused. `apps/demo/tests/smoke.sim` plays by keys through to a game over and a restart, `demo_pointer.sim` the same by pointer, `demo_unplug.sim` unplugs the controller during play, and `demo_rebind.sim` changes the UI scale and the pause bindings, which `demo_relaunch.sim` must find still in force. A last short run starts on the files the keys run left and must show the best score of its rounds.
- **demo, one input at a time:** `demo_flow_mouse.sim`, `demo_flow_keyboard.sim`, `demo_flow_controller.sim` and `demo_flow_touch.sim` each walk the whole flow, and are stopped on the Controls page, on the pause menu and at the end.
- **debug tools:** on a debug preset the smoke script also shows every debug window, types into the console, saves and replays a report, steps a paused game, sets state, rewinds and resumes. When the release preset is built, its demo plays the same commands and must refuse each as `not in this build`.
- **web demo:** `web_smoke.py` opens the `web-debug` demo in a headless browser, on Windows, macOS and Linux: the one `COGS_BROWSER` names (a path or a command), else the first it finds of Edge, Chrome, Chromium and Playwright's Chromium. It first prints the browser's version and its WebGPU adapter, and fails there when the browser gives no device ([web_probe.html](./tools/tests/web_probe.html)). It plays the keyboard flow, raises the UI scale and plays games for 3,000 frames, and saves a frame near the end as `build/web-debug/web_smoke.png`, which must not be blank. The picture is copied from the canvas's texture ([web_picture.js](./tools/tests/web_picture.js)), so it does not show what the browser itself puts on screen. Then it loads the page again in the same browser profile, where the scale and the best score must have come back from IndexedDB. In a second profile it runs console commands, saves a report and carries that game on with `--resume`. It takes a minute or two. A run in which no game scores fails, which by chance should happen about once in a thousand; run it again.
- **web `?debug`:** `web_smoke.py` ends by opening `debug_flag_app.html`, whose debug is off until asked for, with `?debug`: the performance window and the console must be drawn.
- **UI pictures:** `python tools/tests/ui_shots.py` (`--only TEXT` for some of them) takes every screen and dialog of the demo and the gallery at a phone's and a desktop's size and writes them to `build/shots/`, each with its script and log. Nothing should be clipped, overlapping, off-centre or unreadable. Nothing compares them: look at them.
- **Pictures for the documents:** `python tools/doc_pictures.py` (`--only NAME` for one of them, `--out <folder>` for another folder than `docs/img`) makes a new game from the starter outside this checkout, builds it for `web-debug` and saves a picture of its page, as made and with each set of edits in its `PICTURES` table. The same code gives the same files. `verify.py` does not run it.
- Each preset's plain capture smoke also leaves `build/<preset>/smoke/frame.png`, and the errors game one `errors_<run>.png` each.

## Engine 0.0.1

A game has its own repository, which names a version of the engine in `engine.toml` and fetches it; [docs/USING.md](./docs/USING.md) is the guide for making one. Nothing is published yet, so the fetch is rehearsed on this machine.

### The rehearsal

```
python tools/tests/sample_rehearsal.py
python tools/tests/sample_rehearsal.py --all
```

It works under `COGS_REHEARSAL_DIR` (by default `%TEMP%\cogs`). It commits a copy of this working tree to a new repository there, which stands in for GitHub, makes the sample game from the demo, and builds it with the engine fetched from that repository: native debug and `web-debug`, or with `--all` every debug, diagnostic and release preset (`--preset <name>` picks one). It proves that the game holds only the template's and its own files, passes its `ctest` tests, names no folder of this machine in its bundles, and runs from a moved copy when staged, and that each build holds the debug code `engine.toml` asks for and no more. Then it makes a new game from `templates/starter`, builds it with the first preset and runs its tests; where that is `web-debug`, as on Linux, it also plays the page in the browser `web_smoke.py` finds, without a tap and with one, and checks that the pictures (`untapped.png` and `tapped.png` in the starter's build folder) show the sprite and the line of text whole and centred. Each preset builds a whole engine, and so does the starter, so `--all` takes several minutes. It ends with `sample rehearsal: ok (...)`.

With `COGS_CLI` set to a `cogs` program, eg one built with `cargo build --release` in a checkout of [cogs-cli](https://github.com/miniscoggs/cogs-cli), it also makes the starter with `cogs new`, then builds and tests it with `cogs`, for the first preset. The engine comes from an archive packed as GitHub packs a tag, and the cache starts empty, so every tool is downloaded: over 2 GB for web. No script or workflow sets `COGS_CLI`, so this is a check to run by hand, here with a checkout of cogs-cli beside this one:

```
COGS_CLI=../cogs-cli/target/release/cogs python tools/tests/sample_rehearsal.py
```

In PowerShell, set `$env:COGS_CLI` to the path of `cogs.exe` first. If you set `COGS_REHEARSAL_DIR`, name a folder outside this checkout, whose files the rehearsal copies.

### The sample by hand

From an "x64 Native Tools Command Prompt for VS 2022", with this checkout in `C:\src\cogs-engine` (use your own path):

```
set ENGINE=C:\src\cogs-engine
python %ENGINE%\tools\make_game_repo.py --game %ENGINE%\apps\demo --out C:\cogs-sample
cd C:\cogs-sample
cmake --preset windows-msvc-release -DCOGS_ENGINE_DIR=%ENGINE% -DCOGS_CACHE_DIR=%ENGINE%\.cache
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release
```

The folder given to `--out` must be empty or not exist. The game is `build\windows-msvc-release\dist\demo\demo.exe`, a folder that runs wherever it is copied.

### `--debug`

The sample's `engine.toml` has `debug = "flag"` for Windows, so its release build has the debug displays but keeps them off.

| Command | What to expect |
| --- | --- |
| `demo.exe --storage flag-off +show perf` | no window; the log says `cogs-debug: 'show perf' was not run: debug is off, start with --debug to turn it on`; F1 and the grave key do nothing |
| `demo.exe --debug --storage flag-on +show perf` | the log says `cogs-debug: > perf shown`; F1 toggles the window and the grave key opens the console, where `list` shows no `(dev)` command |

On web the sample's release has no debug code at all, so `?debug` shows nothing. In this checkout the release presets have none either: `build\windows-msvc-release\dist\demo\demo.exe --debug` logs `demo: '--debug': not in this build`. [Debug behind a flag](#debug-behind-a-flag) tries the same with a fixture.

### A diagnostic build

```
python tools/verify.py --preset windows-msvc-diagnostic
build\windows-msvc-diagnostic\dist\demo\demo.exe --storage build\diagnostic-by-hand
```

It is optimised and staged like a release, and F1 and the grave key work with no flag. The `perf`, `view`, `assets`, `state`, `log` and `cogs` windows open; `list` shows no `(dev)` command, so there is no `pause`, `set` or `timeline`.

### The last-rung report

```
python tools/verify.py --preset windows-msvc-release
build\windows-msvc-release\tests\errors\errors.exe --storage build\last-rung-by-hand
```

Press **B**: every frame throws. The engine climbs its recovery ladder and ends on "something went wrong" with `A REPORT WAS SAVED.`, and the log says `game: report saved reports/<name>.json (<size> bytes)`. Any key closes it, with exit code 1, and the JSON summary's `report` names the file. Then check it replays:

```
build\windows-msvc-release\apps\headless\cogs_headless.exe replay build\windows-msvc-release\scripts\errors_report\errors_report.lua build\last-rung-by-hand\reports\<name>.json
```

The output includes `state matches`.

### The crash report

Only optimised desktop builds have the crash handler. After the release build above:

```
build\windows-msvc-release\tests\crash\crash_app.exe --storage build\crash-by-hand
```

Press **M** (bad memory access), **B** (abort) or **E** (uncaught exception). About a second later at most the process dies, leaving `build\crash-by-hand\crash.pending`. Run the same command again: the log says `game: crash report saved reports/<name>.json (<size> bytes)` and then `crash: the last run left reports/<name>.json`, `crash.pending` is gone and the game starts as usual. Replay it with `cogs_headless.exe replay` as above, using `scripts\crash_report\crash_report.lua`.

### The toolchain list and the release check

```
python tools/check_toolchains.py
python tools/check_release.py --tag v0.0.1
python tools/release_notes.py
```

The first two print `ok`. The third prints what the GitHub release will say: the changelog's `0.0.1` section, then the table of tools.

To see them fail, change `ninja` in [toolchains.json](./toolchains.json) to `1.12.0`. `check_toolchains.py` then names `docs/TOOLCHAINS.md`, `.github/workflows/dawn.yml` and `cli.json`, which still say `1.13.0`, and configuring the sample above again (`cmake --preset windows-msvc-release` in `C:\cogs-sample`) warns `Cogs: Ninja 1.12.0 is wanted (toolchains.json), found` and your version. Put it back afterwards. A wrong Emscripten or compiler stops configure instead of warning. `python tools/check_release.py --tag v0.0.2` fails and says the tag must be `v0.0.1`.

### Only after publishing

These need the engine on GitHub and hardware that is not here:

- A game fetching the real tag `v0.0.1` from GitHub.
- The release workflow creating the GitHub release, with the changelog section and the toolchain list.
- The sample repository's own CI passing.
- macOS: the diagnostic build of a game in its own repository, and the crash handler on an Intel Mac. CI covers this repository's own build kinds, their staged folders and the crash handler on Apple silicon.
- A machine with only the platform's compiler and `cogs`, following [docs/USING.md](./docs/USING.md).

## The cogs CLI

`cogs`, the command-line tool that makes, builds, tests and runs a game, has its own repository and its own [testing guide](https://github.com/miniscoggs/cogs-cli/blob/main/TESTING.md), which lists every command, what proves it and what still needs a person. Its end-to-end run, `python tools/verify.py --e2e` in a checkout beside this one, builds the starter game with the engine that is **committed** here, so commit a change to `cli.json`, `templates/` or `cmake/` first, then run it.

What to check by hand on this side:

1. **The starter game, on each target.** Make one from this checkout and build it with `cogs`:

   ```
   cogs --engine-dir <this checkout> new my_game
   cd my_game
   cogs --engine-dir <this checkout> run
   ```

   On Windows and on a Mac a window opens; with `--target web`, and always on Linux, the game opens in the browser. A whole yellow cog is centred above the words `Taps: 0`, on black. A click, a tap, Space and a controller's south button each add one. Resizing the window keeps both whole and centred. Repeat with `--profile release`.
2. **The starter's pictures.** After `python tools/tests/sample_rehearsal.py` on Linux, look at `untapped.png` and `tapped.png` in the starter's build folder: the same cog and words, with `Taps: 0` in the first and `Taps: 1` in the second.
3. **The browser playthrough's picture.** After `python tools/tests/web_smoke.py --preset web-debug`, look at `build/web-debug/web_smoke.png`: the demo in play, with its cogs, the catcher and the score. CI's `web-debug` job uploads its own from Chrome as `smoke-web-debug`.

## Not yet tested

These cannot be checked until the hardware is on hand; `docs/BRINGUP.md` lists exactly what to check first for each.

- **A real controller.** Only simulated pads have run: buttons, sticks, labels, capture, hot-plugging and, in a browser, the Gamepad API.
- **A phone or touch screen.** Touch, the safe area of a notched screen, a high display scale, and saving when the app goes to the background.
- **The Mac.** CI builds and tests the `macos-*` presets on Apple silicon, and builds the starter game there with `cogs`. Still open: a window at a Retina pixel density above 1, and Lua, sol2 and Clay under Apple Clang 14.
- **The game template's own CI.** `templates/game/.github/workflows/ci.yml` has only been linted. The release workflow makes the same game and builds and tests it on every target.
- **Web by eye and ear.** The demo has only run in headless Edge and Chromium: how it looks, sounds and goes fullscreen in a real browser, and the error panel there, are unchecked.
