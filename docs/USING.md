# Using Cogs

New to Cogs? Start with [Getting started](./GETTING-STARTED.md), which makes a game and changes it step by step, and [Concepts](./CONCEPTS.md), which explains the ideas behind it. This file is for looking things up.

How to make a game with Cogs. A game has a repository of its own, which names one version of the engine. The command-line tool, [`cogs`](https://github.com/miniscoggs/cogs-cli), downloads that version and the tools that build it, then builds, tests and runs the game. The [README](../README.md) describes what the engine does and how to write scripts, scenes and UI.

## What to install

1. The compiler of the system you are on:
   - **Windows:** Visual Studio 2022, or its Build Tools, with "Desktop development with C++".
   - **macOS:** the Xcode command line tools, with `xcode-select --install`.
   - **Linux:** nothing. Games are built there for the web only.
2. [`cogs`](https://github.com/miniscoggs/cogs-cli#installing), with its install script.

`cogs doctor` says whether anything is missing. `cogs` downloads everything else: the engine, CMake, Ninja, Node, Python and, for web builds, Emscripten, each at the version the engine is built with.

## Start a game

```
cogs new my_game --title "My game"
cd my_game
cogs run
```

This makes the folder `my_game` with the newest engine version, or the one `--engine` names, then builds the game and plays it. No git repository is made.

The name is the `name` of [engine.toml](#enginetoml): lower-case letters, digits and underscores, starting with a letter, but not a name the build uses itself (eg `test`, `install` or `scripts`) or one that starts with `cogs_`. Without `--title` the title is made from it. `--path` names another folder, which must be empty or not exist.

The game is the [starter](../templates/starter), the smallest one with the standard layout: a sprite, and a line of text that counts taps. [Getting started](./GETTING-STARTED.md) goes through its files and changes it. The other files are those of [templates/game](../templates/game), the same in every game.

The demo, [Cog Catcher](../apps/demo), is a whole game to read. With a clone of the engine and Python 3.11 or later, `python cogs-engine/tools/make_game_repo.py --game cogs-engine/apps/demo --out cog_catcher` writes a copy of it.

On Windows, keep the game in a folder with a short path. Build folders nest deeply and paths are limited to 260 characters.

## engine.toml

```toml
[game]
name = "cog_catcher"
title = "Cog Catcher"

[engine]
version = "0.0.1"
modules = ["ui"]

[targets.windows]
debug = "flag"
displays = ["perf"]

[targets.web]
```

| Key | Needed | Meaning |
| --- | --- | --- |
| `[game] name` | yes | The CMake target, executable and bundle name: lower-case letters, digits and underscores, starting with a letter, but not a name the build uses itself or one that starts with `cogs_`. On web it also names where players' files are kept, so do not rename a released game. |
| `[game] title` | yes | The title of the web page. A native window shows `name` until `startGame` sets its `title`. |
| `[engine] version` | yes | Exactly one version such as `0.0.1`, no ranges. The tag `v<version>` is fetched. |
| `[engine] modules` | no | Optional engine modules to link. Only `"ui"` exists. None by default. |
| `[targets.<target>]` | one or more | A table for each target the game supports: `windows`, `macos`, `web`. Configuring for a target with no table is an error. |
| `debug`, in a target | no | What a release build includes: `"none"` (default) or `"flag"`. |
| `displays`, in a target | no | The debug displays of diagnostic and `flag` release builds, of `"perf"`, `"view"`, `"assets"` and `"script"`. All four by default. `"script"` is needed for the game's own displays and commands. |

Anything else in the file, or a value of the wrong type, stops configure with the file, the key and the reason. The game's own version is not here: it is the `version` given to `startGame`.

## Layout

The layout is by convention; nothing configures it.

| Path | Holds |
| --- | --- |
| `engine.toml` | the game's name, engine version and targets |
| `CMakeLists.txt`, `CMakePresets.json`, `cmake/cogs_bootstrap.cmake` | from the template, the same in every game |
| `.github/workflows/ci.yml` | from the template; see [CI on GitHub](#ci-on-github) |
| `tsconfig.json`, `eslint.config.mjs`, `.vscode/` | from the template; they point at the engine through `.cogs/engine` |
| `src/main.ts` | the entry, which calls `startGame` |
| `src/rules/` | the game's rules: deterministic, no imports from `src/view/` or `src/control/` |
| `src/view/` | scenes and UI |
| `src/control/` | input bindings, settings and the app's own state |
| `src/bots/` | players in code, held to the same limits as the rules |
| `src/debug/` | debug commands and displays: `main.ts` for development builds, `displays.ts` for optimised ones |
| `assets/` | textures, fonts and sounds, searched before the engine's own |
| `tests/` | `smoke.sim`, and reports you keep |
| `web/shell.html` | optional, in place of the engine's web page |
| `main.cpp` | optional, in place of the generated one |

The lint rules hold `src/rules/` and `src/bots/` to a subset of TypeScript that behaves the same in Lua; see [Scripts](../README.md#scripts).

## Build and run

In the game's folder, or any folder inside it:

```
cogs run                        build the game and play it
cogs test                       build it and run its tests
cogs build --profile release    build what players get
```

- `--target` is `windows`, `macos` or `web`: by default the system you are on, and `web` on Linux. A Windows game is built on Windows and a macOS one on macOS; web builds work on all three.
- `--profile` is `debug`, the default, `diagnostic` or `release`; see [below](#build-kinds-and-the-debug-flag).
- What follows `--` in `cogs run` goes to the game, eg `cogs run --profile release -- --debug`.
- For web, `cogs run` serves the page to this computer only and opens it in your browser. Ctrl+C stops it.

`cogs help <command>` lists every option.

A build is in `build/<preset>/`, where the preset is `windows-msvc-`, `macos-` or `web-` and the profile. A debug build's executable is `<name>.exe` there, or `<name>` on macOS. Diagnostic and release builds are staged in `build/<preset>/dist/<name>/`, a folder that runs wherever it is copied; on web it is what you upload to a web server. A game has no `package.json` of its own.

## Build kinds and the debug flag

| | `debug` | `diagnostic` | `release`, `debug = "flag"` | `release`, `debug = "none"` |
| --- | --- | --- | --- | --- |
| Debug displays | all | those in `displays` | those in `displays` | none |
| Tools that change the game, hot reload, replay and resume | yes | never | never | never |
| Debug starts | on | on | off until `--debug` | |
| Optimised, staged, with the crash handler on desktop | no | yes | yes | yes |

A `flag` release looks and behaves like any release until it is started with `--debug`, or on web opened with `?debug`. F1 then shows the performance display and the grave key opens the console, when the build has them.

## A local engine checkout

To build against an engine folder on your machine, give any command `--engine-dir <folder>`, or set the environment variable `COGS_ENGINE_DIR` to it. No engine is fetched, and `.cogs/engine` leads there. A checkout of another version than `engine.toml` names only warns. The next command without either goes back to the fetched engine and builds the game afresh.

## The cache

`cogs` keeps what it downloads in `.cogs` in your home folder, or in the folder the environment variable `COGS_HOME` names, and all your games share it: the engine versions, the tools, and the libraries the engine is built with. `cogs cache list` shows it and `cogs cache clean` removes parts of it; see [its guide](https://github.com/miniscoggs/cogs-cli#the-cache). The compiled engine is not shared: each game has its own, in `build/`. `cogs fetch` downloads all a game needs without building it, eg before you go offline.

## Hot reload

On Windows and macOS:

```
cogs run --watch
```

This builds the game, starts it and reloads it each time its TypeScript changes, keeping its state. The first pass may print type errors from the engine's own sources, which a normal build does not have. There is no hot reload on web or in diagnostic and release builds.

## Tests

`cogs test` builds a game and runs its whole check:

| Test | What it does |
| --- | --- |
| `<name>_typecheck` | type-checks the project |
| `<name>_lint` | lints `src/`, with no warnings allowed |
| `<name>_rules` | runs every `*.test.ts` and `*.test.tsx` under `src/`, if there are any, in Lua without a window |
| `<name>_smoke` | on Windows and macOS, runs the game for 120 frames, playing `tests/smoke.sim` if it exists, and fails on a script or graphics error |

Tests import `describe`, `it` and `expect` from `@cogs/engine/testing`; see [Script tests](../README.md#script-tests). The input script format of `smoke.sim` is under [Build and test](../README.md#build-and-test).

## CI on GitHub

The template's `.github/workflows/ci.yml` installs `cogs`, then builds and tests the game for Windows, macOS and web, each for debug and for release, on every push and pull request, and uploads each release's staged folder. If the game does not support a target, take it out of the workflow's matrix.

`COGS_CLI_VERSION` at the top is the version of `cogs` it installs, for a new game the oldest that works with its engine. The engine is the one `engine.toml` names. Everything `cogs` downloads is kept between runs until `engine.toml` or that version changes.

## Reports

A [report](../README.md#reports) is a file that holds a whole game, so that it can be played again. They are saved in `reports/` in the game's folder for the player, named by the `id` given to `startGame`:

- Windows: `%APPDATA%\Cogs\<id>\reports\`
- macOS: `~/Library/Application Support/Cogs/<id>/reports/`
- web: the browser's IndexedDB

`--storage <folder>` puts them, with the saves and settings, in a folder of your choosing.

A build saves one when it gives up on a script, and a diagnostic or release build on Windows or macOS after a crash, at its next start. A debug build also saves one from the console's `report` command and the error panel's button. To watch one, start a debug build with `cogs run -- --replay <report.json>`; the game's `src/debug/main.ts` must import `@cogs/engine/debug/dev/replay_player`, as the demo's does.

Reports in `tests/` are not run by `cogs test`.

## Building without cogs

The template's files also build a game with CMake alone, which someone working on the engine may want. Install these besides the compiler; [toolchains.json](../toolchains.json) is the exact list for this version, and configure compares it with what is installed and warns or stops:

| Tool | Version | For |
| --- | --- | --- |
| Git | any recent | fetching the engine |
| CMake | 3.28 or later | every build |
| Ninja | 1.13 | every build |
| Python | 3.11 or later | every build |
| Node | 24 | compiling and checking scripts |
| Emscripten SDK | 5.0.6 exactly | web builds |

Run CMake from a shell that has the target's toolchain: on Windows an "x64 Native Tools Command Prompt for VS 2022", and for web one where `emsdk_env` has run, which sets `EMSDK`.

```
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

- The first configure fetches the tag `v<version>` of the engine with git and runs `npm ci` in the engine's folder. `COGS_ENGINE_REPOSITORY` names another git repository to fetch from, eg a fork.
- `COGS_ENGINE_DIR`, as an environment variable or with `-DCOGS_ENGINE_DIR=<folder>`, names an engine folder to use instead. The choice is kept in the build tree: to go back, unset the variable and delete `build/<preset>/`.
- Downloads go in `.cache/` in the game's folder. `COGS_CACHE_DIR`, given in either way, keeps them elsewhere. Several games may share one folder, also while they build at the same time.
- `python .cogs/engine/tools/dev.py <name> --build-dir build/windows-msvc-debug` is hot reload, once that preset is configured.
- `python tools/make_game_repo.py --new --name my_game --out <folder>`, in a clone of the engine, makes a new game.

## Not there yet

- `@cogs/engine` is not published to a package registry. It comes with the engine the build uses.
- No command moves a game to another engine version. Change `version` in `engine.toml`, read that version's section of the [changelog](../CHANGELOG.md) and copy over any changes to the template's files.

The [changelog](../CHANGELOG.md) lists the other known limits.

## Contact

Questions and problems: cogs-engine@lewis-scoging.dev
