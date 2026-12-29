# Getting started

This makes a small game with Cogs, runs it, and changes what it says and what it shows. You need to know a little TypeScript and how to type commands in a terminal, but nothing about the engine.

## 1. What you need

Your system's own compiler, which turns the engine's C++ into a program:

- **Windows:** Visual Studio 2022, or its Build Tools, with "Desktop development with C++".
- **macOS:** the Xcode command line tools, which `xcode-select --install` installs.
- **Linux:** nothing. Games are built there for the web only.

[Using Cogs](./USING.md#what-to-install) says more. Everything else is downloaded for you.

## 2. Install `cogs`

`cogs` is the command-line tool that downloads the engine and builds, tests and runs your game. On macOS and Linux:

```
curl -fsSL https://raw.githubusercontent.com/miniscoggs/cogs-cli/main/install.sh | sh
```

It prints a line that puts `cogs` on your `PATH`, so that your terminal can find it. Add that line to the file it names.

On Windows, in PowerShell, which does that part for you:

```
irm https://raw.githubusercontent.com/miniscoggs/cogs-cli/main/install.ps1 | iex
```

Open a new terminal and check that it works:

```
cogs --version
```

It answers with its version and your system. `cogs doctor` says whether the compiler is missing.

## 3. Make a game

```
cogs new my_game
cd my_game
```

The first `cogs new` downloads the engine and two of its tools, about 130 MB. A name is lower-case letters, digits and underscores, and starts with a letter. On Windows, choose a folder with a short path, such as `C:\games`.

These are the files that matter now:

```
my_game/
  engine.toml               the game's name, engine version and systems
  src/
    main.ts                 starts the game
    rules/taps.ts           the rules: what a tap does
    rules/taps.test.ts      tests of the rules
    control/controls.ts     which keys and buttons count as a tap
    view/play.ts            what is on the screen
  assets/
    sprites/cog.png         the picture on the screen
  tests/smoke.sim           a tap for an automatic run to play
```

The other files set up the build, the editor and the checks. They are the same in every game, and you can leave them alone.

## 4. Run it

```
cogs run
```

This builds the game and opens it in a window. On Linux it opens in your browser instead.

The first run is the slow one. It downloads the rest of the tools, then compiles the engine for your game. For the web that took about a minute and a half on a four-core computer with a very fast connection, so expect several minutes on a slower one. Later runs compile only what changed. The downloads are kept in the folder `.cogs` in your home folder and shared by all your games.

A web run, which is what plain `cogs run` does on Linux, needs a browser that supports WebGPU, as current versions of Chrome and Edge do. The first web build also downloads Emscripten, the compiler for the web, which takes 1.6 GB on disk. The page is served to your computer only, until you press Ctrl+C in the terminal.

<!-- made by: python tools/doc_pictures.py --only starter -->
![A yellow cog on a black background, with the text "Taps: 0" below it](./img/starter.png)

Click anywhere, press Space, touch the screen or press the bottom face button of a controller. The number goes up by one each time.

On Windows or macOS, you can run the game in your browser too:

```
cogs run --target web
```

## 5. Change the line of text

Open `src/view/play.ts`. Near the top are the two things this guide changes:

<!-- from: templates/starter/src/view/play.ts:9-10 -->
```ts
const SPRITE = "sprites/cog"; // assets/sprites/cog.png
const message = (taps: number) => `Taps: ${taps}`;
```

`message` is a function that takes the number of taps and returns the text to show. Change its text:

```ts
const message = (taps: number) => `Cogs polished: ${taps}`;
```

Save the file. Close the game's window, or for the web press Ctrl+C in the terminal, and run it again:

```
cogs run
```

This build takes seconds, as the engine is already compiled.

<!-- made by: python tools/doc_pictures.py --only starter-text -->
![The same cog, with the text "Cogs polished: 0" below it](./img/starter-text.png)

### See a change without stopping

On Windows and macOS, the game can stay open while you work on it:

```
cogs run --watch
```

Tap a few times, then change the text in `message` again and save. The game takes the new text a moment later and keeps your count. This is called hot reload. The first lines it prints may include type errors from the engine's own files, which you can ignore.

There is no hot reload for the web: `cogs run --watch --target web` stops with an error. Run the game again there to see a change.

## 6. Change the sprite

A sprite is a picture that the game draws. To use one of your own:

1. Find or draw a PNG. A square one is best, as the game draws it 256 units wide and 256 high, whatever its shape.
2. Save it as `assets/sprites/star.png`.
3. In `src/view/play.ts`, change `SPRITE`:

```ts
const SPRITE = "sprites/star"; // assets/sprites/star.png
```

An asset is a file the game loads, such as a picture, a font or a sound. Its name is its path inside `assets`, with `/` between folders and without the ending. So `assets/sprites/star.png` is `sprites/star`, and there is no list of assets to add it to.

Run the game again with `cogs run`. With a blue star as the PNG, it looks like this:

<!-- made by: python tools/doc_pictures.py --only starter-sprite -->
![A light blue star in place of the cog, above the text "Cogs polished: 0"](./img/starter-sprite.png)

If you see a blurred magenta and black pattern instead, the game did not find the picture. Check that the name in `SPRITE` matches the file's path.

## 7. Run the tests

```
cogs test
```

This builds the game, checks the types and style of your code, and runs its tests. `src/rules/taps.test.ts` checks that the count starts at none and that each tap adds one, without opening a window. On Windows and macOS the game itself is also run for 120 frames with the tap in `tests/smoke.sim` played to it, and the test fails if a script or the graphics report an error.

Your two changes break neither, because the tests look at the rules and not at the words or the picture. This is the second test in `taps.test.ts`:

<!-- from: templates/starter/src/rules/taps.test.ts:11-16 -->
```ts
it("counts each tap", () => {
    const host = new GameHost(tapGame, 1); // 1 is the random seed, which these rules do not use
    host.dispatch({ type: "tap" }, 0);
    host.dispatch({ type: "tap" }, 0);
    expect(host.state).toEqual({ taps: 2 });
});
```

To see a test fail, change `state.taps++` in `src/rules/taps.ts` to `state.taps += 2` and run `cogs test` again. It names the test, what it expected and what it got. Then change it back.

## 8. Where next

- [Concepts](./CONCEPTS.md) explains the ideas behind the files you have just changed: rules, ticks, controls, scenes and the view.
- [Using Cogs](./USING.md) is the guide to look things up in: `engine.toml`, the layout of a game, release builds, the cache and building on GitHub.
- The [README](../README.md#scripts) describes what your scripts can use: [game structure](../README.md#game-structure), [scenes](../README.md#writing-a-scene), [UI components](../README.md#ui-components), [controls](../README.md#controls) and [saved files](../README.md#settings-and-saved-files).
- [Cog Catcher](../apps/demo) is a whole small game to read.
