# Using Cogs

How to make a game with Cogs. A game has a repository of its own, which names one version of the engine; configuring the game fetches that version and builds it with the game. The [README](../README.md) describes what the engine does and how to write scripts, scenes and UI.

## What to install

| Tool | Version | For |
| --- | --- | --- |
| Git | any recent | fetching the engine |
| CMake | 3.28 or later | every build |
| Ninja | 1.13 | every build |
| Python | 3.11 or later | every build |
| Node | 24 | compiling and checking scripts |
| Visual Studio 2022 with "Desktop development with C++" | toolset v143 | Windows builds |
| Xcode | with the command line tools | macOS builds |
| Emscripten SDK | 5.0.6 exactly | web builds |

[toolchains.json](../toolchains.json) is the exact list for this version. Configure compares it with what is installed and warns or stops.

## Start a game

A game's repository is the files of [templates/game](../templates/game), which are the same in every game, and the game's own. A new game starts from the [starter](../templates/starter), the smallest one with the standard layout: a sprite, and a line of text that counts taps. From a clone of the engine:

```
git clone --branch v0.0.1 https://github.com/miniscoggs/cogs-engine.git
python cogs-engine/tools/make_game_repo.py --new --name my_game --title "My game" --out my_game
```

The folder given to `--out` must be empty or not exist. No git repository is made. `--name` is the `name` of [engine.toml](#enginetoml): lower-case letters, digits and underscores, starting with a letter, but not a name the build uses itself (eg `test`, `install` or `scripts`) or one that starts with `cogs_`. Without `--title` the title is made from it. The sprite and the text are at the top of `src/view/play.ts`, the rule that counts is `src/rules/taps.ts` and the keys are in `src/control/controls.ts`.

The demo, [Cog Catcher](../apps/demo), is a whole game to read: `--game cogs-engine/apps/demo` in place of `--new`, `--name` and `--title` writes a copy of it.

On Windows, keep the game in a folder with a short path. The fetched sources nest deeply and paths are limited to 260 characters.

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

Run CMake from a shell that has the target's toolchain:

- **Windows:** an "x64 Native Tools Command Prompt for VS 2022".
- **macOS:** a terminal with the Xcode command line tools.
- **Web:** a shell where `emsdk_env` has run, which sets `EMSDK`.

```
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

The presets are `windows-msvc-`, `macos-` and `web-`, each ending in `debug`, `diagnostic` or `release`. The first configure downloads the engine and its dependencies and runs `npm ci` in the engine's folder. A game has no `package.json` of its own.

A debug build's executable is `build/<preset>/<name>.exe` on Windows. Diagnostic and release builds are staged in `build/<preset>/dist/<name>/`, a folder that runs wherever it is copied. On web, serve the folder that holds `<name>.html` with any local web server, eg `python -m http.server`.

## Build kinds and the debug flag

| | `debug` | `diagnostic` | `release`, `debug = "flag"` | `release`, `debug = "none"` |
| --- | --- | --- | --- | --- |
| Debug displays | all | those in `displays` | those in `displays` | none |
| Tools that change the game, hot reload, replay and resume | yes | never | never | never |
| Debug starts | on | on | off until `--debug` | |
| Optimised, staged, with the crash handler on desktop | no | yes | yes | yes |

A `flag` release looks and behaves like any release until it is started with `--debug`, or on web opened with `?debug`. F1 then shows the performance display and the grave key opens the console, when the build has them.

## A local engine checkout

To build against an engine folder on your machine, set `COGS_ENGINE_DIR` to it, as an environment variable or with `cmake --preset <preset> -DCOGS_ENGINE_DIR=<folder>`. Nothing is fetched, and `.cogs/engine` leads there. A checkout of another version than `engine.toml` names only warns, while a fetched one stops configure.

The choice is kept in the build tree. To go back to the fetched engine, unset the variable and delete `build/<preset>/`.

`COGS_ENGINE_REPOSITORY` names another git repository to fetch from, eg a fork.

## The cache

Downloads go in `.cache/` in the game's folder: the engine and its dependencies (`cpm/`), Dawn (`dawn/`) and tools (`tools/`). Set `COGS_CACHE_DIR`, as an environment variable or a CMake cache variable, to keep them elsewhere. Several games may share one folder, also while they build at the same time. The template keeps `.cache/`, `.cogs/` and `build/` out of git.

## Hot reload

Configure a debug preset, then from the game's folder:

```
python .cogs/engine/tools/dev.py <name> --build-dir build/windows-msvc-debug
```

This builds the game, starts it and reloads it each time its TypeScript changes, keeping its state. The first pass may print type errors from the engine's own sources, which a normal build does not have. Arguments after `--` go to the game. There is no hot reload on web or in diagnostic and release builds.

## Tests

`ctest --preset <preset>` is a game's whole check:

| Test | What it does |
| --- | --- |
| `<name>_typecheck` | type-checks the project |
| `<name>_lint` | lints `src/`, with no warnings allowed |
| `<name>_rules` | runs every `*.test.ts` and `*.test.tsx` under `src/`, if there are any, in Lua without a window |
| `<name>_smoke` | on Windows and macOS, runs the game for 120 frames, playing `tests/smoke.sim` if it exists, and fails on a script or graphics error |

Tests import `describe`, `it` and `expect` from `@cogs/engine/testing`; see [Script tests](../README.md#script-tests). The input script format of `smoke.sim` is under [Build and test](../README.md#build-and-test).

## CI on GitHub

The template's `.github/workflows/ci.yml` builds and tests the `debug` and `release` presets of Windows, macOS and web on every push and pull request, and uploads each release's staged folder. If the game does not support a target, take it out of the workflow's matrix.

The engine's `setup-cogs` action installs the tools. The tag it is used at is the engine version again, so change it together with `version` in `engine.toml`; `make_game_repo.py` writes it for a new game.

## Reports

A [report](../README.md#reports) is a file that holds a whole game, so that it can be played again. They are saved in `reports/` in the game's folder for the player, named by the `id` given to `startGame`:

- Windows: `%APPDATA%\Cogs\<id>\reports\`
- macOS: `~/Library/Application Support/Cogs/<id>/reports/`
- web: the browser's IndexedDB

`--storage <folder>` puts them, with the saves and settings, in a folder of your choosing.

A build saves one when it gives up on a script, and a diagnostic or release build on Windows or macOS after a crash, at its next start. A debug build also saves one from the console's `report` command and the error panel's button. To watch one, start a debug build with `--replay <report.json>`; the game's `src/debug/main.ts` must import `@cogs/engine/debug/dev/replay_player`, as the demo's does.

Reports in `tests/` are not run by `ctest`.

## Not there yet

- `@cogs/engine` is not published to a package registry. It comes with the engine the build uses.
- There is no command-line tool to create a game or move it to another version. To move, change `version` in `engine.toml` and the tag in `.github/workflows/ci.yml`, read that section of the [changelog](../CHANGELOG.md) and copy over any changes to the template's files.

The [changelog](../CHANGELOG.md) lists the other known limits.
