# Cogs

Cogs is a C++20 game engine built on SDL3 and WebGPU (Dawn natively, Emdawnwebgpu on the web). It targets Windows, macOS and the web.

It has a window and fixed-timestep loop, a render interface, sprites, MSDF text, input, audio and a debug overlay. Games are written in TypeScript, compiled to Lua, with a view tree, scenes, tweens, a game clock, hot reload and a headless test runner; Cog Catcher is a small demo game. For a game's menus there is layout (the optional `ui` module), UI components and widgets, pointer, keyboard, controller and touch input with rebinding, saved settings and progress, and recovery from script errors.

What changed in each version is in [CHANGELOG.md](./CHANGELOG.md).

## Documentation

- [Getting started](./docs/GETTING-STARTED.md): a tutorial that makes a game, runs it and changes it.
- [Concepts](./docs/CONCEPTS.md): the ideas behind a game made with Cogs.
- [Using Cogs](./docs/USING.md): what to look up while making a game.
- [Testing](./TESTING.md): how the engine is tested, and what still needs a person.
- [Toolchains](./docs/TOOLCHAINS.md): the tools that build it, and their versions.

## Layout

`engine/<module>/` are the C++ static libraries (`core`, `input`, `render`, `assets`, `audio`, `debug`, `script`, `view`, `ui`, `game`, `dev`); `packages/engine` is `@cogs/engine`, the TypeScript runtime games import; `apps/playground` shows the C++ side alone, with no scripts, `apps/demo` is Cog Catcher (`engine.toml`, `src/rules`, `src/view`, `src/control`, `src/bots`, `src/main.ts`) and `apps/headless` is the script test runner; `templates/game` holds the files every game's repository starts with and `templates/starter` the smallest game to put in it; `cmake/` holds the functions a game is built with; `docs/` holds the guide, the toolchain list's notes and what is still to be checked; `tests/` holds the C++ tests, fixtures and the scripted fixture app; `tools/` holds `verify.py`, `dev.py` and the smoke scripts.

## Build and test

```
python tools/verify.py
```

This configures, builds and tests the native debug preset and `web-debug`, then runs the scripted apps and the playground for a few frames (the widget gallery played with [ui_gallery.sim](./tests/fixtures/ui_gallery.sim), which must log each press; the scripted fixture a second time with `--size`, `--display-scale` and `--safe-area`, whose exit report must show the screen and safe area they give, and a third time with [debug_input.sim](./tests/fixtures/debug_input.sim), whose F1, grave key and presses on the stats must reach the game only in a build without the debug host, and a fourth time with `+show perf` and the console commands of [debug_commands.sim](./tests/fixtures/debug_commands.sim), whose output a build with the debug host must log, and, in such a build, once with two stats on, whose log must name every debug library, once built with `DEBUG none`, whose log must name only the host, once each the demo and the debug tools fixture with `+list`, which must show commands of tier `dev` in a debug build only, once the [debug tools fixture](./tests/fixtures/debug_tools), whose own commands must print and one that throws must not stop it, once more pressing the controls of its [display](#debug-code-in-typescript) with [debug_displays.sim](./tests/fixtures/debug_displays.sim), where a display that throws must be hidden, once the demo with all its displays shown (`perf`, `view`, `assets`, `state`, `log`, `cogs` and, in a debug build, `timeline`), whose exit report must name each as drawn, and twice more on one storage folder typing into the [debug console](#debug-console) ([console.sim](./tests/fixtures/console.sim), [console_again.sim](./tests/fixtures/console_again.sim)), where no typed key may reach the game and the second run must recall the first's line and key bind, and the demo twice more, saving a [report](#reports) from [demo_report.sim](./tests/fixtures/demo_report.sim) and then playing it with `--replay`, which must end in the same state, and three times on one storage folder, where the second run, with [`--resume`](#resume), must start on the screen and in the state that [demo_resume.sim](./tests/fixtures/demo_resume.sim) left and the third, without it, afresh, and once each with [demo_set.sim](./tests/fixtures/demo_set.sim), [demo_commands.sim](./tests/fixtures/demo_commands.sim) and [demo_rewind.sim](./tests/fixtures/demo_rewind.sim), whose reports must hold what the console changed and replay to the same state without a window, the debug tools fixture started with `+pause` and stepped by [debug_step.sim](./tests/fixtures/debug_step.sim), which must run exactly three ticks, and a report saved from the console of the scripted fixture and by the Error panel's button in the errors game ([report.sim](./tests/fixtures/errors/report.sim)), each of which must be whole and match its checksum; and [tests/errors](./tests/errors), a game that throws on request, whose exit report must show the recovery each error calls for, see [Script errors](#script-errors)), failing if the playground reports a WebGPU error, did not load its `sprites/cog` texture, `fonts/inter` font or `audio/click` sound, drew no sprites or needed more than 3 draw calls for its last frame, did not draw the debug overlay on its `--overlay` run (debug presets), or its exit report of memory by category shows none counted for SDL (on web it checks the page, script and wasm were emitted; open `build/web-debug/apps/playground/playground.html` through a local web server to see it). It finds Visual Studio and the Emscripten SDK itself, so it works from a plain shell. `--quick` is native only, `--full` adds the diagnostic presets, with a check that they have the debug host and every display but none of the debug tools, and the release presets, a check that a release scripted app has no development tools and, built without the `ui` module, no Clay code, a check that editing an included shader rebuilds the generated `shaders.h`, a check that the committed test assets match their generator, a check that no release app or script bundle contains debug code, a small project outside the repository that adds the engine and runs it, a check on every diagnostic and release preset that the demo's staged folder names no folder of this machine and that a copy of it runs from elsewhere (natively), an [actionlint](https://github.com/rhysd/actionlint) pass over the workflows ([tools/lint_workflows.py](./tools/lint_workflows.py), which downloads the pinned binary into `.cache/tools/`) and the scripted smoke run ([tools/tests/smoke.py](./tools/tests/smoke.py): the `f1_smoke` scene for 180 frames on WARP with [tests/fixtures/f1_smoke.sim](./tests/fixtures/f1_smoke.sim) as input, which must play one sound, move one cog and write `build/f1_smoke.png` and `build/f1_smoke.log`; then the Cog Catcher demo many times over, by keys with [its smoke.sim](./apps/demo/tests/smoke.sim) (splash, menu, gameplay, pause, menu, gameplay, then confirm once a second to start a new game whenever one is over), by pointer with [demo_pointer.sim](./tests/fixtures/demo_pointer.sim) with a controller unplugged by [demo_unplug.sim](./tests/fixtures/demo_unplug.sim), and with the UI scale and the pause bindings changed by [demo_rebind.sim](./tests/fixtures/demo_rebind.sim), which [demo_relaunch.sim](./tests/fixtures/demo_relaunch.sim) must find still in force at the next launch, and through every screen by mouse, keys, a controller and touch alone with the `demo_flow_*.sim` scripts: each run must end on its expected scene stack with no script or GPU errors and no tick run while paused, the ones that play to the end must log a game over and then a new game, and each writes `build/demo_<run>.png` with a `.log` beside it; then, on a debug preset, the demo's [debug tools](./TESTING.md#debug-tools), and, when the release preset is built, its demo playing the same console commands, each of which it must refuse; then [tools/tests/web_smoke.py](./tools/tests/web_smoke.py) plays the keyboard flow on the `web-debug` demo in a headless browser (Edge, Chrome or Chromium, or the one `COGS_BROWSER` names), saves `build/web-debug/web_smoke.png` from its canvas, raises the UI scale, plays on, carries on with `--resume`, and reloads the page, which must still have the scale and the best score, and then plays a committed report with `?replay=`, and in a second profile runs console commands, saves a report and resumes that game, when it finds a browser) and the [sample rehearsal](#adding-the-engine-to-another-project), which `--sample` runs alone, `--preset <name>` runs one preset from [CMakePresets.json](./CMakePresets.json). Run the playground yourself with `--frames N --exit` to stop after N frames, `--software` to render on the CPU (WARP), `--capture <file.png>` to save the last frame `--overlay` to start with the debug overlay shown (debug builds; F1 toggles it), the same as `+show perf`: an argument starting with `+` begins a console command, which ends at the next argument starting with `+` or `--`, and runs before the first frame (`+list` lists the commands; a release build logs each as `not in this build`), `--scene <name>` to pick a scene (`f1_smoke`, the default; `clear`, `triangle`, `placeholder` and `text_sizes` exist for documentation screenshots) and `--simulate <file>` to play an input script: one step per line, frames counted from 0, `#` for comments. A step is `frame action` (presses and releases a key bound to the action) or `frame` and a command: `pointer x y` (a left click at window pixels), `pointer` or `touch` with `down`, `move` or `up` before the position, `key`, `keydown` or `keyup` and a key name (eg `Left Shift`), `pad`, `paddown` or `padup` and a button (eg `south`, `dpad_up`), `axis` with a name and a value from -1 to 1 (eg `left_x -1`), `padremove`, or `command` and a console command (eg `command hide perf`); the controller is simulated, so none need be connected. `--size WxH` opens the window at a size in points (any app); `--display-scale S` and `--safe-area L,T,R,B` (points from each edge) stand in for what the system reports, in a scripted app only. On quit the playground prints a one-line JSON summary last (frames, ticks, draw calls, sprites, confirms, voices played, pointer moves, GPU errors and memory peaks; a scripted app's has its own fields, see below). The playground's content lives in [apps/playground/scenes/](./apps/playground/scenes) behind a small `Scene` interface of its own. In the `f1_smoke` scene Escape quits, Space, Enter or a tap counts a `confirm` (printed on quit) and plays a click, Backspace (`cancel`) plays a chime, P pauses the cogs, and a click or touch moves the nearest cog under the pointer. The tools and versions it expects are listed in [toolchains.json](./toolchains.json), which configure compares with what is installed and [docs/TOOLCHAINS.md](./docs/TOOLCHAINS.md) describes.

A diagnostic or release preset also crashes the game in [tests/crash](./tests/crash) in three ways, each of which must leave a report that replays, and checks that no other app can crash on purpose.

`python tools/verify.py --full` is the single command that proves the local build. [TESTING.md](./TESTING.md) walks through running the demo, the widget gallery and the playground on Windows and in Chrome, what to try with each kind of input and what each feature should look and sound like.

Shaders are WGSL in [shaders/](./shaders); a line `#include "common.wgsl"` is resolved at build time by [cmake/cogs_shaders.cmake](./cmake/cogs_shaders.cmake), and C++ includes the results from `shaders.h` as `cogs::shaders::<name>`.

Native builds download the pinned Dawn from this repository's GitHub Releases at configure time and check its SHA-256. To use another build, run `python tools/dawn/build.py` (into `.cache/dawn/local`, about 5 minutes on Windows; used only when this repository is built on its own with that cache) or point the CMake cache variable `COGS_DAWN_LOCAL_DIR` at a Dawn install; [cmake/cogs_dawn.cmake](./cmake/cogs_dawn.cmake) explains the lookup order. Web builds download Dawn's Emdawnwebgpu package at configure time.

Everything downloaded is kept in `.cache/` (`cpm/`, `dawn/` and `tools/`); set `COGS_CACHE_DIR`, as an environment variable or for CMake alone as a cache variable, to keep it elsewhere. Several projects, and builds that run at the same time, may share one folder. The dependencies are archives with a stated SHA-256 ([cmake/cogs_archive.cmake](./cmake/cogs_archive.cmake)), so only a game that fetches the engine itself needs git. A game built with the [`cogs`](https://github.com/miniscoggs/cogs-cli) command-line tool uses one cache for all games instead, which holds the engine versions and the tools too: `.cogs` in the home folder, or the folder `COGS_HOME` names.

To choose the tools a configure uses, set the CMake cache variables `COGS_NODE`, `COGS_NPM` and `Python3_EXECUTABLE`. Otherwise they are found on `PATH`.

### Adding the engine to another project

A game in a folder of its own starts from [templates/game](./templates/game): `CMakeLists.txt`, `CMakePresets.json` with this repository's preset names, the [bootstrap](./templates/game/cmake/cogs_bootstrap.cmake), and the editor and lint settings, none of which a game needs to change. It adds its `engine.toml`, `src/` and `assets/`. `python tools/make_game_repo.py --game apps/demo --out <empty folder>` writes the template with an existing game's files, here the demo's, and `--new --name my_game --title "My game"` in place of `--game` writes a new game from [templates/starter](./templates/starter), whose `{{name}}`, `{{title}}` and `{{engine_version}}` it fills in. `verify.py` type-checks and lints that game in every run ([check_new_game.py](./tools/tests/check_new_game.py)).

```toml
[game]
name = "cog_catcher"   # target, bundle and file names: [a-z][a-z0-9_]*
title = "Cog Catcher"  # window and page title

[engine]
version = "0.0.1"      # exactly one version, no ranges
modules = ["ui"]       # optional modules to link, by default none

[targets.windows]      # one table for each target the game supports: windows, macos, web
debug = "flag"         # what a release build is to include: "none" (default) or "flag"
displays = ["perf"]    # of perf, view, assets and script, by default all

[targets.web]
```

The bootstrap adds the engine as a subproject: the folder named by `COGS_ENGINE_DIR` (a cache or environment variable) when that is set, else the tag `v<version>` of `COGS_ENGINE_REPOSITORY`, fetched into the cache. A fetched engine of another version stops configure; a local one only warns. [tools/read_engine_toml.py](./tools/read_engine_toml.py) checks the file, and anything it does not know stops configure with the key and the reason. 

A game is built in one of three profiles, `COGS_PROFILE`, which the presets `<target>-debug`, `<target>-diagnostic` and `<target>-release` set and [cmake/cogs_profile.cmake](./cmake/cogs_profile.cmake) turns into what is compiled in. Without a preset a `Debug` build is `development` and any other `release`.

| | `development` | `diagnostic` | `release`, `debug = "flag"` | `release`, `debug = "none"` |
| --- | --- | --- | --- | --- |
| Debug host | yes | yes | yes | no |
| Displays | all | those in `displays` | those in `displays` | none |
| Tools that change a game, hot reload, replay and resume | yes | never | never | never |
| Debug starts | on | on | off, until the game is started with `--debug` | |
| Optimised | no | yes | yes | yes |

In a `flag` build started without `--debug` (on web, opened without `?debug`) nothing of the debug code can be seen or reached: no window, no console, no bound key and no command, the first of which logs that debug is off. F1 and the grave key are then the game's, and a script error is recovered from and not held. With the flag it behaves as a diagnostic build. The other profiles take `--debug` and change nothing, and a scripted app with no debug host logs that it is not in the build.

In this repository there is no game to ask, so its diagnostic presets have every display and its release presets no debug code, whatever the demo's `engine.toml` says.

`cogs_add_game()` ([cmake/cogs_game.cmake](./cmake/cogs_game.cmake)) builds the game in the current folder, [as a scripted app](#scripted-apps), from the standard layout: `tsconfig.json`, `src/main.ts` and `assets/`, which every game has, and when they are there `src/debug/main.ts` and `src/debug/displays.ts` (the [debug entries](#debug-code-in-typescript)), `main.cpp` and `web/shell.html` in place of the engine's own. It registers the game's checks with CTest, so `ctest` is a game's whole gate: `<name>_typecheck`, `<name>_lint`, `<name>_rules` (every `*.test.ts` under `src/`, if any) and, natively, `<name>_smoke`, which runs the game for 120 frames playing `tests/smoke.sim` when it exists and fails on a script or WebGPU error. [apps/demo](./apps/demo/engine.toml) is built this way inside this repository.

A diagnostic or release build of a game is staged in `dist/<name>/` of its build tree, which runs wherever it is copied: the executable, its runtime libraries, `assets/`, `engine_assets/` (the engine's own) and `scripts/` with the bundle and its map, without font sources (`.ttf`) and notes (`.md`); on web, the page and the files Emscripten writes beside it. The executable finds the folders beside itself, and [cmake/cogs_private_paths.cmake](./cmake/cogs_private_paths.cmake) keeps the building machine's folders out of it, out of its dependencies too. A development build reads the source folders instead, which hot reload needs, and cannot be moved.

The project gets the engine's libraries and `cogs_headless`, without its tests, playground and demo (`COGS_BUILD_TESTS`, `COGS_BUILD_PLAYGROUND` and `COGS_BUILD_DEMO` are on by default only when the engine is the top-level project), and its cache is its own `.cache/` unless `COGS_CACHE_DIR` says otherwise, as `cogs` does. `python tools/verify.py --sample` rehearses all of this without GitHub, under `COGS_REHEARSAL_DIR` (by default `cogs` in the system's temporary folder): it commits a copy of the working tree to a new git repository there, makes a game's folder from the demo, and has it fetch the engine from that repository, build natively and for web, and pass its tests ([sample_rehearsal.py](./tools/tests/sample_rehearsal.py), whose `--preset` picks other presets and `--all` builds every debug, diagnostic and release one; each build must hold the debug code `engine.toml` asks for and no more, and with an optimised one a copy of the staged folder must run from elsewhere). Last it builds and tests a new game from the starter, with the first preset only, and does so again through the `cogs` program that `COGS_CLI` names, when it is set. `python tools/tests/consumer_check.py`, in `--full`, builds [tests/consumer](./tests/consumer) there: a small game with no optional module and, beside it, a program that links the engine's libraries itself.

Scripts outside the engine's folder need a link to it, because TypeScriptToLua bundles only files under the project's own folder: configuring makes `.cogs/engine` beside the project's `tsconfig.json` (a junction on Windows, a symbolic link elsewhere), so keep `.cogs/` out of git. The project's `tsconfig.json` extends `./.cogs/engine/`[tsconfig.game.json](./tsconfig.game.json), its `eslint.config.mjs` re-exports the default of `./.cogs/engine/`[tools/eslint/game.mjs](./tools/eslint/game.mjs), and both work after the first configure. TypeScript, TypeScriptToLua and ESLint are the engine's own: configuring runs `npm ci` in the engine's folder when its `node_modules` is missing or older than `package-lock.json`.

The engine's version is set in [cmake/cogs_version.cmake](./cmake/cogs_version.cmake) alone. `packages/engine/package.json`, its entry in `package-lock.json`, `tests/core/version_test.cpp` and the `engine.toml` of the demo and of `tests/consumer` repeat it, and `verify.py` fails when one differs. So do `toolchains.json`, the newest section of `CHANGELOG.md` and the guide's link in the template's README, which [tools/check_release.py](./tools/check_release.py) checks, with the version of `cogs` that the template's CI installs, the oldest `cli.json` allows; with `--tag vX.Y.Z` it checks a tag as well. [cli.json](./cli.json), what a command-line tool reads about this version, states it too, and [tools/check_toolchains.py](./tools/check_toolchains.py) checks that.

## Scripts

Games are written in TypeScript and compiled to Lua with [TypeScriptToLua](https://typescripttolua.github.io/). The repository root is an npm workspace (`npm ci` installs it; `verify.py` does that for you when `node_modules` does not match `package-lock.json`): [packages/engine](./packages/engine) is `@cogs/engine`, the runtime games import, which talks to C++ only through the global table `cogs_native` declared in its `src/native.d.ts` (an optional module has its own, eg `src/ui/native.d.ts`, and so has the debug [script bridge](#debug-libraries), `src/debug/native.d.ts`). The `tsconfig.json` of a game in this repository extends [tsconfig.base.json](./tsconfig.base.json) (a game elsewhere extends [tsconfig.game.json](#adding-the-engine-to-another-project)) and maps `@cogs/engine` to the package's source with `paths`, so the runtime is compiled into each bundle. Relative imports are extensionless (`./rules`), which TypeScriptToLua needs. `.tsx` files compile with the classic JSX factory: a file that holds JSX imports `h` (and `Fragment` for `<>...</>`) from `@cogs/engine/ui`. In CMake, `cogs_add_scripts(<target> PROJECT <tsconfig> OUTPUT_NAME <name> [ENTRY <file>])` from [cmake/cogs_scripts.cmake](./cmake/cogs_scripts.cmake) builds the project into `build/<preset>/scripts/<name>/<name>.lua` with its source map before `<target>`, fails the build on a type error, and on web preloads it at `/scripts/<name>`. The bundle holds only the entry (`ENTRY`, or the project's `tstl.luaBundleEntry`) and what it imports, never the project's tests: it is built from a project generated in `build/<preset>/script_projects/<name>/`, while type-checking and lint use the game's own `tsconfig.json`.

`npm run typecheck` type-checks every script project, `npm run lint` runs ESLint ([eslint.config.mjs](./eslint.config.mjs), over the rules every game gets from [tools/eslint/game.mjs](./tools/eslint/game.mjs)) and `npm run test:lint-rules` tests the lint's own rules; `verify.py` runs all three before building. Code under `src/rules/` and `src/bots/` must keep to a safe subset that behaves the same in Lua and is deterministic ([tools/eslint/safe-subset.mjs](./tools/eslint/safe-subset.mjs)): no `for...in`, `Object.keys`/`values`/`entries` or iterating a `Map` or `Set`; no `Math.random`, `Date`, timers, `console` or `async`; no imports from `src/view`, `src/control` or `@cogs/engine` other than `@cogs/engine/rules`; no `delete`, array holes or writes to `length`; `undefined`, never `null`; `sort` only with a comparator; no numbers in template strings or `+` joins; and `/` only directly inside `Math.floor(...)` or `Math.trunc(...)`. A `*.test.ts` file in those folders keeps to the subset too, but may import the rest of `@cogs/engine` (its `testing` library and `GameHost`). Outside a `debug/` folder nothing may import [debug code](#debug-code-in-typescript) ([tools/eslint/debug-boundary.mjs](./tools/eslint/debug-boundary.mjs)).

### Game structure

A game's rules are one `defineGame({ stateVersion, initial, apply, observe, legalActions, terminal })` from `@cogs/engine/rules`: `apply(state, action)` changes plain-data state and returns events, and a `tickRate` makes the game real-time, with a `{ type: "tick" }` action per fixed step. Randomness comes from the seeded generator kept in the state (`createRng`, `nextInt`, `nextFloat`, `shuffle`). `GameHost` from `@cogs/engine` runs a game: `dispatch(action, playTime)` and `tick()` return the events numbered (and stamped with the tick when there is a clock), or a failure after rolling the state back when `apply` throws. `host.toReplay()` is the seed plus the action log; `runReplay` plays one back to the same state and events, and `serialisePlain`/`parsePlain` write and read state and replays as deterministic JSON. `cogs_headless replay <bundle.lua> <replay.json>` plays a saved replay, or a [report](#reports), through the bundle's `runReplay` export, which calls `replayFile` with the game, and for a replay prints `final state hash <hex>`; `cogs_add_script_replay_test(<name> PROJECT <tsconfig> REPLAY <replay.json> HASH <hash>)` makes that a CTest test that pins the hash natively and on web.

`host.listen({ accepted, rejected, ticked })` tells a listener of every action and tick; what it gets are copies, it cannot run the game itself, and one that throws is reported and removed. `host.restore(saved)` replaces a running host's game in place with what `host.save()` returned, and `savedAt(game, replay, snapshot, position)` works out what that was at an earlier tick (or, in a turn-based game, after that many actions) from a `host.takeSnapshot()` taken before it. After a restore call the app's `rebuildViews()`. An action type with a dot in it is never the game's own: `cheat.win` goes to the function under `cheat` in the definition's `extensions`, is logged and replayed like any other, marks the replay `devOnly`, and is rejected as unknown when the game has no such extension.

### Script tests

Script tests are TypeScript files named `*.test.ts` or `*.test.tsx` that import `describe`, `it`, `beforeEach` and `expect` (`toBe`, `toEqual`, `toThrow`, `toBeTruthy`, `toHaveLength`, each reversible with `.not`) from `@cogs/engine/testing`. `toEqual` is deep, treats a missing key and an `undefined` one as equal, and names the path that differs. They run in Lua on the headless runner, never under Node: `cogs_add_script_tests(<name> PROJECT <tsconfig>)` generates an entry importing every test file in the project's `src/`, bundles it to `build/<preset>/scripts/<name>/<name>.lua` and registers the CTest test `<name>`. `cogs_headless test <bundle.lua> [--filter <text>]` ([apps/headless](./apps/headless)) runs a bundle without a window, GPU or audio, prints one `FAIL <file.ts:line>: <test>: <message>` line per failure and then a count, and exits non-zero when a test failed or none ran. Run it from the repository root (or a game's own folder, when that is elsewhere) with a relative path so failures name files relative to it; on web it runs under Node (`node cogs_headless.js test ...`) and reads the real file system.

### Scripted apps

A game's executable is added with `cogs_add_scripted_app(<target> PROJECT <tsconfig> ASSETS <dir> [SOURCES main.cpp] [TITLE <title>] [SHELL <shell.html>] [MODULES ui] [DEBUG <library>...|none] [DEBUG_FLAG] [STAGED] [DEBUG_ENTRY <file>] [DISPLAY_ENTRY <file>])` ([cmake/cogs_scripts.cmake](./cmake/cogs_scripts.cmake)); [tests/scripted_app](./tests/scripted_app/CMakeLists.txt) is one, and a game with the standard layout uses [`cogs_add_game()`](#adding-the-engine-to-another-project) instead. Its one source file, `COGS_SCRIPTED_APP_MAIN(COGS_APP_BUNDLE, COGS_APP_ASSETS_DIR)` from `cogs/game/scripted_app_main.h`, is generated unless `SOURCES` gives another. Assets are looked up in the app's `ASSETS` folder and then among the engine's own ([packages/engine/assets](./packages/engine/assets): the default theme's font and click), so a game replaces one with a file of the same path, whatever its extension. On web the page is the engine's [shell.html](./engine/game/web/shell.html) with `TITLE`, by default the target's name, unless `SHELL` gives another. `ScriptedApp` (`cogs_game_app`, [engine/game](./engine/game)) owns the renderer, assets, audio and a `GameRuntime` (`cogs_game`: the view tree, tweens, game clock and script host, usable without a window or GPU). `MODULES` links optional parts of the engine, each a `RuntimeModule` ([runtime_module.h](./engine/game/include/cogs/game/runtime_module.h)) that adds natives and runs after the script every frame; `ui`, which lays nodes out, is the only one (the debug library `script` is a module too). `DEBUG` picks the [debug libraries](#debug-libraries), all by default, `DEBUG_FLAG` keeps them off until the app is started with [`--debug`](#adding-the-engine-to-another-project) (`cogs_add_game()` passes it for a release build whose target has `debug = "flag"`), `STAGED` builds the app into a [folder that can be moved](#adding-the-engine-to-another-project), as `cogs_add_game()` asks for in optimised builds, and `DEBUG_ENTRY` and `DISPLAY_ENTRY` name the game's [debug entries](#debug-code-in-typescript). `ScriptedApp` takes the usual flags (`--frames`, `--exit`, `--software`, `--capture`, `--overlay`, `--simulate`, `--size`, `--display-scale`, `--safe-area`, `--storage`), `--replay` for a [report](#reports), `--resume` to [carry on](#resume) from the last run, `--no-error-pause`, `--debug` and `+` console commands, which run once the script has loaded, quits with a failure code when the renderer or the script fails for good, keeps input meant for the debug windows away from the game (presses that start on one, the wheel over one, keys while one wants them, and always F1 and the grave key), and ends its exit report with one JSON line: frames, ticks, draw calls, sprites, script errors and what was done about them, the debug windows drawn in the last frame (`panels_drawn`), live nodes, the scene stack the script reported, the screen's size and safe-area insets in dp, WebGPU errors and memory peaks.

The game's entry file calls `startGame({ id, title, version, designSize, controls, settings, game, seed, app, scenes, controller, start, input, gameEvent, frame, recover })` from `@cogs/engine`: `id` names the folder the player's files are kept in (see [Storage](#storage)), `controls` comes from `defineControls` (see [Controls](#controls)), `settings` from `defineSettings` (see [Settings and saved files](#settings-and-saved-files)), `game` is a `defineGame` definition the app hosts in a `GameHost`, `app` is the optional store from `defineApp` (see [App state](#app-state)), and `scenes` and `controller` are the scenes and the function that says which of them to show (see [Writing a scene](#writing-a-scene)). The engine then calls one function a frame with one reused table: ticks to run, alpha, real delta, finished tweens and input events in arrival order (window events such as a resize come first, as they arrive outside the input stream). Each hook is called protected: one that throws is logged with its TypeScript traceback, counted and skipped (see [Script errors](#script-errors)). The view is `createNode`, `createSprite` and `createText` (wrappers whose `position`, `rotation`, `scale` and `opacity` read and write the engine, with `tween(...)`, `setTint`, `setParent` and `destroy()`; `setSprite`, `setText` and `setBox` replace what a node draws, `setSize` gives it the box its drawable fills, and `setLayout`, in an app with the `ui` module, has the engine work that box out), `wait(seconds)` for timers, `viewMetrics()` for the window (the screen's size and safe insets in dp, its pixel size, the display and UI scales), `setUiScale` for the player's scale (0.75 to 1.5), and `assets`, `audio`, `clock`, `input` and `platform` (what the player can be offered: `platform.supports("fullscreen")` or `("quit")`) for the rest. A `resize` event carries the same measurements as `viewMetrics()` whenever any of them changes; the `input` hook of `startGame` sees every one, a scene's only while it is on top. Engine objects cross as integers packing slot, generation and kind; a destroyed node or a handle of the wrong kind is a script error naming the native in a debug build and is logged once and ignored in a release one. The natives `GameRuntime` registers are checked against those `native.d.ts` and its modules' typings declare in debug builds, so the typings cannot drift.

### Writing a scene

A scene is a TypeScript module that builds its nodes in `enter`; the game's scene controller says which scenes are wanted from the game state, and the engine reconciles. This one shows a line of text that fades out:

```ts
import { createText, defineScene, viewMetrics } from "@cogs/engine";

import { cogCatcherGame } from "../rules/cog_catcher";

export default defineScene(cogCatcherGame, {
    id: "hello",
    assets: { font: { font: "fonts/inter" } },
    enter: (ctx) => {
        const { width, height } = viewMetrics();
        const hello = createText(ctx.screen, {
            font: ctx.assets.font,
            text: "Hello",
            size: 64,
            horizontal: "centre",
            vertical: "middle",
            position: { x: width / 2, y: height / 2 },
        });
        ctx.run((function* () { yield hello.tween({ opacity: 0 }, { duration: 1 }); })());
    },
});
```

Add it to `startGame`'s `scenes` and return its id from the controller (the demo's is `sceneStack`) to show it. `apps/demo/src/view/` has the real ones.

### UI components

`@cogs/engine/ui` draws menus and HUDs from function components in `.tsx` files, for an app built with `MODULES ui`. The host elements are `<box>` (`fill`, `radius`, `border`, `borderColor`), `<text>` (`font`, `size`, `color`, `textAlign`, `wrap`, its words as `value` or children) and `<image>` (`texture`, `tint`); each is one view node, takes the layout properties of `setLayout` plus `opacity`, `visible` and `layer`, and hands its `ViewNode` to a `ref`, eg to tween it. A render sets only the properties that changed. The hooks are `useState`, `useReducer`, `useEffect`, `useRef`, `useMemo` and `useContext` (with `createContext`).

```tsx
import type { FontHandle } from "@cogs/engine";
import { h } from "@cogs/engine/ui";

function Lives(props: { font: FontHandle; lives: number }) {
    return (
        <box anchor="topLeft" offset={{ x: 16, y: 16 }} direction="row" gap={8}>
            <text font={props.font}>Lives {props.lives}</text>
        </box>
    );
}
```

A scene shows it with `ctx.mount(<Lives font={ctx.assets.font} lives={3} />)` until it exits; elsewhere `mountUi(parent, element)` does. Both return a handle with `update(element)` and `unmount()`. Setting state renders nothing at once: `startGame` renders what changed once after each dispatch and once a frame, after the scenes. A component whose props are all the same (`===`) as in the last render is skipped, unless its state or a context it reads changed. Siblings are matched by `key`, and those without one by type, in order, so give a key to siblings of one component that come and go. A component or effect that throws is logged and takes down only the UI it was mounted with, which a later `update` mounts again.

`useGameState(selector)` and `useAppState(selector)` read the rules' state and the app store's, and render the component again only when what the selector returns changes after a dispatch or a frame's ticks. A selected table is compared, and copied, one level deep, so select the values shown and not a table of tables.

Host elements take event handlers: `onPress`, `onRelease`, `onClick`, `onEnter`, `onLeave`, `onDragStart`, `onDrag`, `onDragEnd` and `onOutside` for pointers, `onFocus`, `onBlur`, `onNav`, `onConfirm` and `onCancel` for the focus. An event goes to the element it happened to and then to those around it until a handler returns `true`; `onOutside` stays with its own element. Pointers press only elements with `interactive`, and keys and controllers focus only those with `focusable`. An `onNav` nobody handles moves the focus, and an `onConfirm` nobody handles clicks the focused element. `scope` confines pointers and focus to what is inside, eg for a dialog, and `inert` keeps them out. The hooks `usePressable`, `useFocusable` and `useDraggable` return the state a widget draws and the `props` to spread on its element:

```tsx
function Button(props: { onClick: (this: void) => void; children?: UiNode }) {
    const press = usePressable({ onClick: () => props.onClick() });
    const focus = useFocusable();
    return (
        <box fill={press.pressed ? DARK : LIGHT} border={focus.focusVisible ? 2 : 0} {...press.props} {...focus.props}>
            {props.children}
        </box>
    );
}
```

The top scene is a scope, and everything under the topmost `overlay` scene is inert. When a scope comes on top while the player uses keys or a controller and the `"ui"` context is active, the focus goes back to where it was in that scope, else to its `autoFocus` element, else to the first focusable one; the first direction pressed with nothing focused does the same, eg after a pointer opened the scope. A scene remembers that place after it exits and across a hot reload. A running transition drops presses, directions, confirms and cancels. In tests, `installFakeNatives()` has `fireUi(node, type)` to send an element an event and `runFrame({ ticks, events })` to run a frame of the game `startGame` started.

### Widgets

`@cogs/engine/widgets/<name>` has the ready-made components, one module each, so a bundle holds only the ones it imports: `Label`, `Panel`, `Image`, `Button` (`label`, `onPress`, `disabled`, `autoFocus`), `Toggle` (`label`, `value`, `onChange`), `Slider` (`value`, `min`, `max`, `step`, `onChange`, `onCommit`), `Hint` (`action`, `text`) and `Modal` (`title`, `onClose`, `maxWidth`). `Button`, `Toggle` and `Slider` also take `disabled` and `autoFocus`. The widgets take layout properties like the host elements, except `Modal`, which centres itself, and `Hint`.

```tsx
import { Fragment, h, useState } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";
import { Label } from "@cogs/engine/widgets/label";
import { Modal } from "@cogs/engine/widgets/modal";
import { defineStrings } from "@cogs/engine/widgets/strings";

const { t } = defineStrings({ quit: "Quit", lose: "You lose {points} points.", stay: "Stay" });

function Menu(props: { points: number }) {
    const [asking, setAsking] = useState(false);
    return (
        <>
            <Button anchor="centre" label={t("quit")} onPress={() => setAsking(true)} />
            {asking && (
                <Modal title={t("quit")} onClose={() => setAsking(false)}>
                    <Label>{t("lose", { points: props.points })}</Label>
                    <Button label={t("stay")} onPress={() => setAsking(false)} autoFocus />
                </Modal>
            )}
        </>
    );
}
```

A `Slider` is moved by a press or drag, or a step at a time by left and right while focused, so keys cannot leave it sideways: stack what is to be focused in one column. `onChange` fires as it moves and `onCommit`, with the press sound, when the player lets go or steps it by key. A `Hint` shows the words `text` returns around the label bound to `action` on the device used last, and nothing on touch:

```tsx
<Hint action="pause" text={(button) => t("pauseHint", { button })} /> // "Press {button} to pause"
```

`Modal` closes on cancel or a press outside, through `onClose`. Render it last and at the top of what is mounted: inside a `<box>` it would be laid out as one of the box's children. Colours, sizes, motion and sounds are tokens of a theme (`@cogs/engine/widgets/theme`). `defineTheme` changes some of the default theme's, `<ThemeProvider theme={...}>` gives the result to the widgets inside, and `useTheme()` reads it in a component of your own. The default theme loads the assets `fonts/inter` and `audio/click`, which come with the engine. `defineStrings` makes a missing key, or a missing value for a `{name}` placeholder, a compile error.

[tests/ui_gallery](./tests/ui_gallery) shows every widget, on two pages. `python tools/tests/ui_shots.py` writes pictures of it in each state, and of every screen of the demo, at a phone's and a desktop's size, to `build/shots/` for you to look at; with `--debug` it takes the debug windows instead. Add a line to its `SHOTS` table for a new screen or state.

### App state

`defineApp({ initial, apply })` makes a store for what is not the game's own state, eg the current screen or whether a menu is open. `apply(state, action)` changes the state in place, and is undone and logged when it throws. Given to `startGame` as `app`, its `dispatch` has the scene controller asked again at once, so the controller can answer from `app.state`. A hot reload keeps the state, with the initial value for any field that is new.

### Controls

`defineControls({ contexts, presets })` names a game's actions, each in one context, and for each device (`keyboard`, which counts the mouse, and `controller`) a list of named presets, the first being the default. A preset maps actions to bindings: SDL scancode names, `mouse:left`/`middle`/`right`, `pad:south`, `axis:left_x+`, `touch` or `drag`. A preset binding an unknown action, or a scene naming an unknown context, is a compile error. A scene lists the `contexts` whose actions work while it is on top (`"ui"` for the engine's menu actions); `contextsStayActive` keeps them under other scenes too. A game with no scenes has all of its contexts active. The engine's own `confirm`, `cancel`, `pointer_press`, `pointer_drag` and `quit` always work.

```ts
const controls = defineControls({
    contexts: { play: ["left", "right", "pause"] },
    presets: { keyboard: [{ id: "standard", bindings: { left: ["Left", "A"], right: ["Right", "D"], pause: ["P"] } }] },
});
```

The player's choice is plain data, `{ preset, overrides }` per device. `defaultControls`, `rebindControls` (which swaps with an action of the same context that has the binding), `controlsAreCustom`, `resetControls` and `resolveControls` are pure functions on it. `input.apply(selection)` puts one in force, `input.selection()` returns it, `input.capture(device, done)` hands over the next press as a binding, `input.label(action)` says what to show for an action on the device used last (nothing on touch), `input.bindingLabel(binding)` does for one binding, and `input.device()` names that device. In a component, `useInputLabel(action)` and `useControlsSelection()` read the label and the choice and render again when they change; `useInputLabel`, `input.label` and `Hint` also know the engine's `ui.confirm` and `ui.cancel`. A press meant to cancel a capture (`Escape`, `pad:east`) is handed over like any other, so a rebinding page checks for it. `apps/demo/src/view/controls_page.tsx` is a whole one. The `input` hooks also hear `inputDevice`, `gamepadConnected` and `gamepadDisconnected` (the controller in use only).

### Storage

`Storage` ([engine/storage](./engine/storage)) keeps a game's small `.json` text files in one folder, and in folders one level below it (`reports/<name>.json`), which `list(folder)` lists: the per-user folder SDL gives for `Cogs/<id>` (`%APPDATA%\Cogs\<id>` on Windows, `~/Library/Application Support/Cogs/<id>` on macOS), or the one `--storage DIR` names. A write goes to a temporary file, the current file becomes `<name>.bak` and the temporary one is renamed into place, so a crash never leaves half a file; one that turns out damaged can be set aside as `<name>.corrupt`. Scripts reach it through the files below. A `GameRuntime` given neither a `storage_dir` nor `use_player_folder` keeps nothing, so tests touch no player's folder.

On web, `cogs_add_scripted_app` links [storage_pre.js](./engine/storage/web/storage_pre.js), which loads the files from the browser's IndexedDB before the program starts and stores them after every write and when the page is hidden. The database is named after the app's CMake target, so renaming the target loses sight of what players saved. If loading fails or takes over 5 seconds the game runs with no files and stores nothing, which leaves the saved ones as they were.

### Settings and saved files

`defineSettings({ schema, defaults })` makes a game's settings, typed by their defaults, with `get(key)`, `set(key, value)` and, in a component, `useSetting(key)`. Given to `startGame` as `settings`, they are loaded before `start` runs. The engine adds and applies three of its own: `audio.masterVolume`, `ui.scale` and `display.fullscreen`. The player's choice of controls is kept with them: whatever `input.apply` puts in force is saved, and is back in force at the next start, except that a device whose preset or actions the game no longer has goes back to its default. Changes save half a second after the last one, and at once when the app closes, goes to the background or is hot reloaded.

```ts
const settings = defineSettings({ schema: 1, defaults: { "hud.showTimer": true } });
settings.set("audio.masterVolume", 0.5);
```

`definePersisted({ kind, name, schema, defaults })` describes any other file of plain data, with `load()` and `save(data)`, and `defineProgress({ schema, defaults, merge })` one for the player's progress, whose `merge(left, right)` combines two copies. Each file has a header naming its kind, its schema version, the game (`startGame`'s `id` and `version`) and the engine, and a checksum of the data in every kind but settings. `load()` returns the data and an `outcome`: `ok`, `backup` (the file was damaged or gone), `defaults` (so was the backup) or `missing` (nothing was ever saved). A file that cannot be used, which includes one with another schema version, is kept as `<name>.json.corrupt`.

### Script errors

Everything the engine calls in a game (scene hooks, UI handlers, renders, effects, tasks, the rules) goes through `guarded(what, fn, ...)` in [packages/engine/src/errors](./packages/engine/src/errors/guarded.ts), and whatever is caught through `reportError` beside it to one record in C++ (`GameRuntime::last_error()`). After a frame with errors, however many, the engine recovers by one rung of a ladder ([error_ladder.h](./engine/game/include/cogs/game/error_ladder.h)):

1. What threw is skipped. UI it took down, or a scene whose `enter` it stopped, is tried once more.
2. The top scene exits and enters again, with no transition and the assets it has.
3. The game goes back to its last snapshot (before the last action, or up to a second in a real-time game) and every scene is built again.
4. The settings are saved, every scene exits and forgets its view memory, and the game's `recover` hook puts its app store back on the menu. Progress is written whenever the game saves it, so there is none left to save here.
5. The engine gives up on the script. It saves a [report](#reports), draws a plain message itself that says so, any key or tap closes it, and the app exits with a failure code. A bundle that does not load or start ends here at once.

An error within 5 seconds of a rung climbs to the next, a later one uses the same rung again, and after 30 seconds without any the ladder starts over. An action or tick the rules throw on counts as an error too, although it is undone, so check `legalActions` before dispatching what a player may not do.

A debug build stops first: the clock's `debug` reason is held (a script's own `clock.pause("debug")` is a separate hold, which Resume leaves in place), the script is not called, and an Error panel shows the message, the traceback and what was running, even with the overlay hidden. Resume carries on with the ladder, Copy copies the text, Save report writes a [report](#reports) about the error, and a hot reload that loads ends the hold. A hot reload that fails shows its error in the same panel while the old version runs on. `--no-error-pause` recovers at once, as release builds do. The exit report has `recovery_rungs` (each rung used, in order), `error_holds` and `error_panel_frames`, and `report` when the last rung saved one.

### Debug console

In a debug build the grave key (the one left of 1, whatever it types on the layout) opens and closes a console across the top of the window, which has the keyboard while it is open. Enter runs the line, Up and Down recall the last 200, and Tab completes the command, then each argument, going through the candidates listed under the line. `list` shows the commands and `help <command>` how to use one. `bind <key> <line>` has a key, by its place on the keyboard, run a line while the console is closed, and the game no longer sees that key; `bind` lists them and `unbind <key>` removes one. F1 starts bound to `toggle perf`, the performance display. `report` saves a [report](#reports) and prints its path. `stat <name> [on|off]` turns on a small readout along the bottom of the window: `fps`, `frame`, `draws`, `memory`, `ticks` and, in a scripted app, `calls` (natives the script called in the frame). `pause` stops the game's ticks and its tweens, `step [count]` runs that many ticks, one a frame, with the tweens moving by as much, and stays paused, `resume` ends either, and `timescale <factor>`, from 0 to 8, sets how fast ticks run; the performance display says who holds the clock (`tools` for these, `error`, or the game's own reasons) and its scale. A game adds commands of its own from [TypeScript](#debug-code-in-typescript). The lines and binds are kept in `console.json` in the game's [storage](#storage) folder; the playground, which has none, forgets them.

Commands can also be given at launch, `+show perf +bind F5 version`, and in a `--simulate` script (its steps are listed in [input_script.h](./engine/core/include/cogs/core/input_script.h)): `10 command show perf`, or typed with ``10 key ` ``, `14 text show perf`, `18 key Return`.

### Reports

A report is a file that holds a whole game, so that it can be played again elsewhere: the build, why it was saved, the replay from the seed, the final tick and the hash of the final state, the app's state, `devOnly` (the replay needs handlers only a debug build has) and, for an error, what was running, the message, the traceback and, when the rules threw it, the action with the tick and the number of logged actions before it. It is `reports/<UTC date and time>-<n>.json` in the game's [storage](#storage) folder, with the header and checksum of any [saved file](#settings-and-saved-files); `parseReport` in [report.ts](./packages/engine/src/app/report.ts), which also writes it, reads one back.

Three things save one in a debug build: the console's `report` command, whose report holds the rules' last failure if there was one; the Save report button of the Error panel; and, in a game whose debug entry imports `@cogs/engine/debug/dev/auto_report`, any action or tick the rules throw on, once for each message and five times a session at most. Each logs `cogs-debug: report saved <name> (<bytes> bytes)`. On web the command and the button also offer the file as a download.

A build of any kind with no Error panel on screen saves a report when it gives up on the script (the last rung of the [ladder](#script-errors)), with the reason `gave-up`: it logs `game: report saved <name> (<bytes> bytes)`, the closing message says so and the exit report has its name as `report`. The script writes it if it still can. If not, the engine does, from its black box ([black_box.h](./engine/game/include/cogs/game/black_box.h)): a copy of the replay and of the host's last snapshot that `startGame` keeps up to date as text. Such a report also holds that `snapshot` and the last 200 lines logged (`log`), and lacks the app's state. Its state hash is of the snapshot, so it is checked there and not at the end of its replay. Log lines and tracebacks may name folders of the player's machine.

A diagnostic or release build on Windows or macOS also leaves the black box's game when the process itself crashes: by a bad memory access or another fatal exception or signal, an abort or an uncaught C++ exception ([crash_handler.h](./engine/core/include/cogs/core/crash_handler.h)). The handler writes `crash.pending` in the storage folder, without allocating, locking or calling the script, and then lets the process end as it would have. The next run turns that file into a report with the reason `crash`, whose error's message says what happened, before the game's own code sees any of it: it logs `game: crash report saved <name> (<bytes> bytes)`, and the running game has the name as `app.crashReport`, in that run alone, to tell the player. A file that cannot be read is set aside as `crash.pending.corrupt`. A crash before `startGame` has the rules running leaves nothing.

`cogs_headless replay <bundle.lua> <report.json> [--expect-fixed]` plays one again with the rules alone, in a bundle such as the demo's [headless.ts](./apps/demo/src/headless.ts), whose `runReplay` returns `replayFile(game, text, { expectFixed, version })`. It warns when the report came from another version of the game or the engine, and exits 1 unless the final state (for a report from the black box, the one at its snapshot) is the one the report holds. For an error the rules threw it then applies the failing action again where it failed and prints `failing action: reproduced` or `fixed`; `--expect-fixed` also fails unless it is fixed. A `devOnly` report needs a bundle whose entry imports the game's debug code, and is refused by any other. `cogs_add_script_report_test(<name> PROJECT <tsconfig> REPORT <report.json> [ENTRY <file>] [EXPECT_FIXED])` makes it a CTest test, as [tests/CMakeLists.txt](./tests/CMakeLists.txt) does with those in [tests/fixtures/reports](./tests/fixtures/reports). A traceback holds the paths of the machine that saved the report, so take them out before committing one.

To watch one, start the app with `--replay <report.json>`, in a build with the `dev` library and a game whose debug entry imports `@cogs/engine/debug/dev/replay_player`. The game starts from the report's seed on the screen the player was on, shut off from input, and gets each logged action on its tick, or every 0.3 seconds when it is turn-based. At the end it is paused, `cogs-debug: replay finished: state matches` (or `differs`) is logged, and the exit report has `"replay":"match"` (or `"differ"`). A build that cannot replay logs that `--replay` is not in it. The web demo's debug page fetches a report first: `?replay=<url>&args=--replay%20/replay.json`.

### Debug libraries

Debug code is left out of a build, not switched off in one. It comes in static libraries, each built when a CMake variable that follows from the build's [profile](#adding-the-engine-to-another-project) says so, and each with a name for `cogs_add_scripted_app(... DEBUG <library>...)`:

| Name | Library | Variable | What it is |
| --- | --- | --- | --- |
| (always) | `cogs_debug` ([engine/debug](./engine/debug)) | `COGS_DEBUG_HOST` | the host: windows, stats, commands, the console and the error panel |
| `perf` | `cogs_debug_perf` | `COGS_DEBUG_DISPLAYS` | the performance display and its stats: frame times, the game clock, draw calls, memory and calls from script by group |
| `view` | `cogs_debug_view` | `COGS_DEBUG_DISPLAYS` | the view tree display: both roots as trees, and the selected node's properties with its box outlined on screen; with its checkbox ticked, a click on the game selects the node drawn there and does not reach the game |
| `assets` | `cogs_debug_assets` | `COGS_DEBUG_DISPLAYS` | the assets display: what each scope holds, with each asset's path, state and reference count |
| `script` | `cogs_debug_script` | `COGS_DEBUG_DISPLAYS` | the script bridge: console [commands and displays written in TypeScript](#debug-code-in-typescript) |
| `tools` | `cogs_debug_tools` | `COGS_DEBUG_WRITE_TOOLS` | tools that change a running game: the [time commands](#debug-console), and what lets scripts add `dev` commands and dispatch [debug actions](#debug-code-in-typescript) |
| `dev` | `cogs_dev` ([engine/dev](./engine/dev)) | `COGS_DEV_TOOLS` | [hot reload](#hot-reload), except on web, playing a [report](#reports) with `--replay`, and carrying on from the last run with [`--resume`](#resume); on web also the page's test hooks `?sim=`, `?replay=` and `?report=1` ([page_pre.js](./engine/dev/web/page_pre.js)) |

`COGS_DEBUG_DISPLAYS` is the list of those names to build; the others are on or off. With the host off all are. An app is linked with those it asks for that the build has, all of them by default and the host alone with `DEBUG none`. Each has one registration function, given a `DebugTarget` ([debug_library.h](./engine/game/include/cogs/game/debug_library.h)) before the game loads, and logs `cogs-debug: <name>` (`cogs-dev: tools` for `dev`) when it is called; `linked_debug_libraries()` in [scripted_app_main.h](./engine/game/include/cogs/game/scripted_app_main.h) lists them. An app that is not scripted links them with `cogs_link_debug` ([cmake/cogs_debug.cmake](./cmake/cogs_debug.cmake)) and calls the function itself, as the playground does with `perf`.

### Debug code in TypeScript

A game's debug code lives in its `src/debug/`, and the engine's in `packages/engine/src/debug/`. It has two entries, and which one is bundled follows the build:

- `src/debug/main.ts` (`DEBUG_ENTRY`), when the write tools are built, as in a debug build. It imports `./displays`, then the tools, and the normal entry last, so that they are ready when the game starts.
- `src/debug/displays.ts` (`DISPLAY_ENTRY`), when the script bridge is built without them, as in a diagnostic build. It imports the displays alone, and the build adds the normal entry after it.

With neither, the bundle is the normal entry's. Since `displays.ts` and the files in `src/debug/displays/` end up in optimised builds, of all debug code they may import only `@cogs/engine/debug/commands`, `/imgui`, `/displays` and `/displays/*`, and each other; lint fails anything else. A command of tier `dev` defined there is left out, with a line in the log.

 Lint fails an import of `@cogs/engine/debug/*`, or of a path through a `debug/` folder, from a file outside one. `verify.py` checks that no app's bundle holds a test file or the testing library, that the demo's holds the entry its build calls for, that no diagnostic bundle holds the engine's or a game's debug tools (`debug/tools/`, `debug/dev/`, `debug/actions`), and that no release bundle holds a module from a `debug/` folder or the text `imgui` or `cogs-debug`.

Cog Catcher's debug code (`apps/demo/src/debug/`) is a worked example. It adds the commands `spawn <lane>`, `remove <cog>`, `score <n>`, `lives <n>` and `goto <menu|settings|controls|game>`, the debug actions `debug.spawn` and `debug.remove`, and the window `cogs` (`show cogs`), in `displays/`, to which `cogs_tools.ts` adds buttons in a debug build.

`defineCommand` from `@cogs/engine/debug/commands` adds a console command:

```ts
defineCommand({
    name: "pick",
    help: "takes a part out of the box",
    tier: "dev", // "display" for one that only shows something
    args: [{ name: "part", type: "choice", complete: () => session.app?.state.parts ?? [] }],
    run: ({ part }, out) => out(`picked ${part}`),
});
```

An argument's `type` is `int`, `number`, `bool`, `text` (a word, or several in double quotes), `choice` (from a fixed `choices` list, or from `complete(prefix)`, which is asked each time and can read the running game), `key` (its name as bindings write it) or `rest` (what is left of the line, last only), and `optional: true` lets it be left out. The console parses and checks the line, so `run` gets each value by name with its own type. A command that throws, or whose `complete` does, is logged and counted as a script error and prints one line in the console; the game is not held or recovered. A `dev` command is left out, with a line in the log, of an app that links neither the `tools` nor the `dev` library, so a build that may only show the game has none. After a hot reload the new script's commands replace the old one's. The module needs the `script` library and fails to load without it. In tests import `fakeConsole` from `@cogs/engine/testing` before the debug code: `fakeConsole.run(line)` returns what a line prints and `fakeConsole.complete(line)` what Tab would offer. [tests/fixtures/debug_tools](./tests/fixtures/debug_tools) is a game with such commands.

`defineDisplay` from `@cogs/engine/debug/displays` adds a window, opened with `show <name>`, whose `draw` fills it with calls from `@cogs/engine/debug/imgui` each frame it is shown:

```ts
defineDisplay({
    name: "parts",
    title: "Parts",
    size: { width: 300, height: 200 }, // when it first opens; optional
    draw: () => {
        for (const part of session.app?.state.parts ?? []) {
            pushId(part); // sets this row's button apart from the others'
            text(part);
            sameLine();
            if (smallButton("Pick")) {
                session.app?.dispatch({ type: "pick", part });
            }
            popId();
        }
    },
});
```

Two displays come with the engine, each added by importing it from the game's debug entry: `@cogs/engine/debug/displays/state` (`show state`, the game's and the app's state as trees) and `@cogs/engine/debug/displays/log` (`show log`, the latest actions, rejections and events, filtered by type).

Debug code changes the game only through actions, so that they are logged, saved in a [report](#reports) and replayed. `defineDebugAction` from `@cogs/engine/debug/actions` defines one, logged with the type `debug.<name>`, and `dispatchDebug` sends it to the running game from a command or a display:

```ts
const spawn = defineDebugAction("spawn", (state: CatcherState, { lane }: { lane: number }) => {
    state.cogs.push({ id: state.nextId++, lane, y: 0 });
    return []; // the game's events it caused
});
dispatchDebug(spawn, { lane: 2 });
```

`dispatchDebug` throws in an app without the `tools` library. A report that holds such an action is `devOnly`: the bundle that replays it imports the files that define them and calls `installDebugActions(game)`, as the demo's [debug/headless.ts](./apps/demo/src/debug/headless.ts) does.

Importing `@cogs/engine/debug/tools/edit` from the debug entry adds the engine's own, `debug.set`, in two forms: the command `set <path> <value>`, eg `set cogs.2.lane 1` (Tab completes the path, arrays count from 0), and controls in place of the game's values in the `state` window, which it also adds. A value keeps its type, a path must already be there, and the app's state is only shown. A headless bundle imports `@cogs/engine/debug/tools/set_value` instead, which needs no debug library.

Importing `@cogs/engine/debug/tools/timeline` adds going back in time: the command `rewind <seconds>` takes the game to where it was and pauses it there, and `show timeline` opens a window with a slider over the ticks (or the actions of a turn-based game) that can be gone to, buttons for one step back and forward, **Back to live** and **Resume from here**. While the game is held at an earlier point the player's input is shut out and nothing is lost: going forward or back to live ends in the same state. Playing on from there makes that point live and drops what came after it, by **Resume from here** or by anything else that runs or changes the game: `resume`, `step`, `set` or a debug action. The state is worked out again from the nearest of 120 snapshots, one a second or one an action; `configureTimeline({ interval, depth })` changes either. The app's state, eg its current screen, is not taken back, and a hot reload starts the timeline afresh.

A control is given its value each frame and returns what it is now: `button` and `smallButton` (whether pressed), `checkbox`, `sliderNumber`, `dragNumber`, `inputNumber` (these three take `whole: true` for whole numbers), `inputText` and `combo`. There are `text`, `textColored`, `textWrapped`, `plotLines` and `tooltip` to show things, `separator`, `sameLine`, `spacing`, `indent`, `pushId`, `beginDisabled` and `beginChild` to lay them out, and `treeNode`, `collapsingHeader` and `beginTable` (with `tableHeaders`, `tableNextRow` and `tableNextColumn`) for structure. What is opened must be closed, innermost first: `unindent`, `popId`, `endDisabled` and `endChild` always, `treePop` and `endTable` only when the opening call returned true. Getting that wrong, or calling any of them outside a display's `draw`, is a script error. A display that throws is logged and counted as a script error, prints one line in the console and is hidden; the game is not held or recovered. After a hot reload a display that was shown still is, drawn by the new script. In tests `fakeDisplays` from `@cogs/engine/testing` stands in for ImGui: `fakeDisplays.draw(name)` returns what a display draws, `press(name, label)` draws it with a button pressed and `set(name, label, value)` with a control changed.

### Hot reload

`python tools/dev.py <app> [-- app arguments]` runs a scripted app (a `cogs_add_scripted_app` target, eg `scripted_fixture_app`) with hot reload: it builds the native debug preset, starts `tstl --watch` on the project the app's bundle is built from (its debug entry when it has one) and launches the app, and stops the watcher when the app exits or on Ctrl+C. `--build-dir <dir>` builds and watches the app in any configured build tree with `COGS_DEV_TOOLS` on instead, eg that of a game outside this repository. The watcher writes beside the app's bundle (`<name>.watch/`); each finished build has its map's sources rewritten (`build_script_bundle.mjs --map-only`) and is copied over the bundle the app reads. The watcher's first pass may report type errors from the engine's own sources, eg from JSDoc `{@link}` targets in `packages/engine/src/view/tween.ts`, that a normal build does not; later passes are clean.

Hot reload is `cogs_dev` ([engine/dev](./engine/dev)), built only in the `development` profile (`COGS_DEV_TOOLS`, on in the debug presets alone; on web the library has no hot reload); `verify.py` fails if any app of a diagnostic or release preset contains its code. It polls the bundle and its map a few times a second and, once both have stopped changing, swaps at a frame boundary: the running script saves the game (state, action log, seed, ticks, event numbering and every scene's view memory) as plain-data text, a new `GameRuntime` loads the new bundle with it while the old one keeps running, takes over the old clock's pause reasons, time scale and play time, and the old runtime is destroyed with its nodes, tweens and Lua state. The scene controller rebuilds the stack with no transition, and assets both versions use stay loaded throughout. A bundle that fails to load is logged and ignored, with the old version still running, until the files change again. When the game's `stateVersion` changed, it restarts, or replays its action log into the new rules if its definition sets `onStateVersionChange: "replay"`; a replay stops at the first action the new rules reject and logs it.

### Resume

A build with the `dev` library writes `resume.json` to the game's [storage](#storage) folder as the app closes, `--frames N --exit` included, and on web also when the page is hidden: what a hot reload carries over, with the clock's ticks, play time and time scale, under a header with the game's `stateVersion`, the bundle's hash and a checksum. `--resume` carries on from it, on the same screen at the same tick, also when the code has changed since. Pauses are not kept: the scenes hold the clock or not, as ever. Without the flag the file is ignored. When it is missing, damaged, or of another game or `stateVersion`, the game starts afresh and `cogs-dev: resume skipped: <reason>` is logged; so it is with `--replay`, which plays a game of its own. The web demo's debug page takes it as `?args=--resume`.

## View tree

`cogs_view` ([engine/view](./engine/view)) holds what a game shows as a `ViewTree` of nodes in a slot map, addressed by generational `NodeHandle`s. Each node has a parent-relative position, rotation (radians, clockwise) and scale, visibility, opacity, a layer and optionally a sprite (texture asset, size, tint, UV rectangle, pivot), text (font asset, string, size, colour, anchors) or box (fill, corner radius, border). A node may also have a size: its position is then its box's top left, its drawable fills the box (text is placed inside it, and a box drawable needs it), and it rotates and scales about the box's centre. There are two permanent roots: the world, drawn through the world camera, and the screen, drawn over it; the world shows a design size fitted to the window and centred, while the screen covers the whole window in dp from its top left. `set_metrics` gives the tree the window's pixel size, display scale, UI scale and safe-area insets (a dp is display scale x UI scale pixels), `screen_size` and `safe_rect` answer in dp, and sized nodes on the screen snap to whole pixels while unrotated and unscaled. `window_to_view` turns a window pixel into either root's coordinates. Transforms and opacity multiply down the tree, a hidden node hides its subtree, and layers order drawing within a root with ties going to tree order. Destroying a node destroys its subtree, and a node cannot move under its own subtree. `render(pass, batch, assets)` draws and flushes each root through its own camera; a `SpriteBatch` can be flushed any number of times in a frame. A texture that is not ready draws the placeholder, and text waits for its font.

A node may also carry a `LayoutStyle` ([layout_style.h](./engine/view/include/cogs/view/layout_style.h)), set with `set_layout`: a row or column direction, padding, gap, width and height (`fit`, `grow`, a number of dp or a percentage of the parent), minimum and maximum sizes and the alignment of its children. `cogs_ui` ([engine/ui](./engine/ui)) works out the boxes: `LayoutPass::run(tree, assets)`, called once a frame before drawing, sets the position and size of every node with a style, and does nothing until a style, a text, the tree or the window changes. A node with a style whose parent has none is a layout root, placed by `anchor`, `pivot` and `offset` in the safe area, or in the whole window with `edge_to_edge`. A text node with a style wraps to its width (unless its `TextStyle` says `wrap = false`), is as high as its lines, and aligns each line by its horizontal anchor. A percentage of a parent ignores the minimum and maximum. The solver is [Clay](https://github.com/nicbarker/clay), which only `engine/ui/src` includes; the module is optional, so a program that does not link it contains none, which `verify.py` checks in a release preset. A scripted app built with `MODULES ui` runs the pass every frame after its script, which styles nodes with `ViewNode.setLayout({ direction, padding, gap, width, height, ... })`: a length is a number of dp, `"fit"`, `"grow"` or a percentage such as `"50%"`, and `anchor` and `pivot` are one of nine points such as `"bottomRight"`. A text takes `wrap` and `textAlign`. In tests, `installFakeNatives()` records each node's style and its `setBox` stands in for the solver.

`UiRouter` (also in `engine/view`) decides which node gets each pointer and holds the one focused node. A node with a size can be marked `interactive`, any node `focusable`, `inert` (its subtree takes neither pointers nor focus) or a `scope`: the scope drawn last, eg an open modal, confines pointers and focus to its subtree and takes every press outside its box. A pointer belongs from press to release to whoever had it at the press, so one that goes down on a button never reaches the game, as a pointer event or as a `mouse:`, `touch` or `drag` action (`Input::set_pointer_claim`, which `ScriptedApp` connects). `GameRuntime` adds the engine's own `ui` context to every action map (arrows, Enter, Space and Escape; d-pad, left stick, south and east buttons), whose actions reach the script as `uiNav`, `uiConfirm` and `uiCancel` for the focused node; held directions repeat. The events are in `native.d.ts`; `startGame` does not pass them to a game's `input` hooks.

## CI

[.github/workflows/ci.yml](./.github/workflows/ci.yml) runs `python tools/verify.py --preset <preset>` on every push and pull request for `windows-msvc-debug`, `macos-debug` and `web-debug` (each uploads the playground and the demo; the Windows job also runs the scripted smoke, the playground's and the demo's, takes the UI pictures, and uploads their captures, logs and pictures), and does the same for each target's `diagnostic` and `release` presets, whose jobs upload the demo's staged folder. One more Windows job runs `python tools/verify.py --sample`. Each preset's job appends a size table from `python tools/report_sizes.py --preset <preset>` to its summary (for the playground and the demo: the executable natively; on web the `.js`, `.wasm` and `.data` a browser downloads, and their total; and the demo's script bundle; for the demo of a native diagnostic or release preset, everything in its staged folder). [.github/workflows/dawn.yml](./.github/workflows/dawn.yml), run by hand, builds and packages Dawn on Windows and macOS, adds the matching Emdawnwebgpu package and publishes all three as the release `dawn-<tag>-<toolchain key>` with a `SHA256SUMS` file; its summary prints what to set in `cmake/dawn_version.cmake` and `toolchains.json` to switch native builds to it. Both have run successfully, though not with every job they have now; what has not run yet is listed in [docs/BRINGUP.md](./docs/BRINGUP.md).

[.github/workflows/release.yml](./.github/workflows/release.yml) runs on a pushed `v*` tag, or by hand on `main` with **Publish the release** ticked, which also makes the tag. It checks the tag against everything that states the version (`python tools/check_release.py --tag <tag>`), makes the sample game from the demo and builds and tests it on Windows, macOS and web with the engine at that commit, fetched from GitHub when the tag is there already, then creates the GitHub release with the notes `python tools/release_notes.py <tag>` prints: the version's section of [CHANGELOG.md](./CHANGELOG.md) and the toolchain list. Run by hand without the tick it is a dry run, which publishes nothing. In both runs by hand the sample fetches the commit from the job's own checkout. The sample jobs install `cogs` from its own release, the oldest version `cli.json` allows, so that version of `cogs` must be released before the engine is tagged.

A game's repository starts with [a CI workflow of its own](./templates/game/.github/workflows/ci.yml), which installs `cogs` and builds the game with it; this repository's own CI uses the [setup-cogs](./.github/actions/setup-cogs/action.yml) action. `python tools/lint_workflows.py` lints all of these.

## Contact

Questions and problems: cogs-engine@lewis-scoging.dev

## Licence

Cogs is released under the [MIT License](./LICENSE). Bundled third-party code and assets keep their own licences: see [docs/TOOLCHAINS.md](./docs/TOOLCHAINS.md) and the licence files beside them (for example [packages/engine/assets/fonts/src/LICENSE.txt](./packages/engine/assets/fonts/src/LICENSE.txt)).
