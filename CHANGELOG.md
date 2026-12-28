# Changelog

What changed in Cogs, written for someone making a game with it. A game names one exact version in its `engine.toml`.

Versions are semantic. They stay at 0.x while the API settles, and a new minor version may break things, so read its section before you move a game to it.

## 0.0.1

### Added

- **Platform and rendering:** a window and a fixed-timestep loop on Windows, macOS and the web, drawing through WebGPU with sprites, boxes, MSDF text and cameras that fit a design size to the window.
- **Input:** keyboard, mouse, controller and touch, named actions in contexts, presets and rebinding.
- **Audio:** sounds with a master volume.
- **Assets:** textures, fonts and sounds loaded by path, held by scopes and released with them. The engine brings the default theme's font and click, which a game can replace.
- **Scripting and hot reload:** games written in TypeScript and compiled to Lua, deterministic rules with seeded randomness, script tests without a window, and reloading of a running game as you edit.
- **Scenes and the view tree:** nodes with transforms and layers, scenes with transitions, tweens and a game clock.
- **UI and widgets:** the optional `ui` module with layout, components and hooks in TSX, focus for keys and controllers, and ready-made widgets with a theme.
- **Persistence:** saved settings, player progress and other files, written so that a crash leaves no half file, in the per-user folder or the browser's IndexedDB.
- **The error ladder:** a script error is recovered from step by step, from skipping what threw to returning to the menu.
- **Debug tools:** a console, stats, performance, view tree, asset and state displays, a rewind timeline, and commands and displays of the game's own.
- **Build kinds:** development, diagnostic and release builds, with the `--debug` flag for releases that carry debug displays. Optimised builds run from any folder.
- **Crash reports:** a report that replays when the engine gives up on a script and, on Windows and macOS, after a crash.
- **The command-line tool:** [`cogs`](https://github.com/miniscoggs/cogs-cli), released on its own, makes a game, downloads the engine version it names and the tools that build it, and builds, tests and runs it. All your games share one cache of what it downloads. [Using Cogs](./docs/USING.md) starts there.
- **`cli.json`:** what `cogs` reads about this engine version: the presets, the engine's own commands, and each tool's version, address and SHA-256.
- **The game template:** what a game's own repository starts with, `engine.toml`, and `cogs_add_game()`, which builds the game and registers its type check, lint, rules tests and a smoke run. A CI workflow for GitHub builds and tests it on every target.
- **The starter game:** what `cogs new` makes, a sprite and a line of text that counts taps, with a rule, its test and a scripted run.
- **Dependencies without git:** the libraries the engine is built with are downloaded as archives, each checked against its SHA-256, and builds that run at the same time can share them.

### Known limits

- `@cogs/engine` is not published to a package registry. A game gets it from the engine folder its build uses.
- `cogs` has no command to move a game to another engine version, and does not install the system's compiler.
- There is no prebuilt engine: each build tree compiles it.
- Android is not supported.
- There are no macOS `.app` bundles, installers, code signing or store builds.
- There is no crash handler on the web.
- There are no content folders with schema validation, and no previewer.
- On macOS, the engine's demo is built and tested as every build kind, but only the development build of a game in its own repository has been. The crash handler has been run on Apple silicon only.

### Toolchains

[toolchains.json](./toolchains.json) lists the tools and versions this release is built with.
