# Concepts

The ideas behind a game made with Cogs, each shown in the [starter](../templates/starter), the game that `cogs new` makes. It counts taps. If you have not made and run it yet, [Getting started](./GETTING-STARTED.md) does that first. The [README](../README.md#scripts) describes each function in full.

## 1. The shape of a game

A game has four kinds of thing:

- The **state** is everything that is true in the game now, as plain data: numbers, strings, lists and objects without methods.
- An **action** is a request to change the state, such as "tap".
- The **rules** apply an action. They change the state and return **events**, which say what happened.
- The **view** draws the state and reacts to the events.

![A loop: the player's press becomes an action in control, the rules apply it to the state and return events, and the view reads the state, reacts to the events and shows the player the result](./img/concepts-loop.svg)

In the starter, the state is one number. There is one action, `tap`, and one event, `tapped`:

<!-- from: templates/starter/src/rules/taps.ts:17-24 -->
```ts
initial: (): TapState => ({ taps: 0 }),
apply(state: TapState, action: TapAction): TapEvent[] {
    switch (action.type) {
        case "tap":
            state.taps++;
            return [{ type: "tapped", taps: state.taps }];
    }
},
```

`initial` makes the state a game starts with. `apply` is the only place where the state changes. If it throws an error, the engine puts the state back as it was before the action.

The view asks for a change with `ctx.dispatch(action)`. It can read the state, but must never write to it, and nothing stops you if you try.

**The mistake this prevents:** keeping the score in the text that shows it. When the truth is in one place, the screen can be thrown away and built again from the state at any time. That is how hot reload keeps your count.

More: [Game structure](../README.md#game-structure).

## 2. Ticks and frames

A **frame** is one drawing of the screen. How many there are each second depends on the player's computer. A **tick** is one step of the rules, and there is a fixed number of them each second, on every computer.

The starter has no ticks: its rules run only when an action arrives. Such a game is called turn-based. The view still runs every frame, so things on the screen can move. Here it changes the text only when a tap has happened:

<!-- from: templates/starter/src/view/play.ts:37-39 -->
```ts
on: {
    tapped: (ctx, event) => line?.setText(lineStyle(ctx.assets.font, event.taps)),
},
```

A game where time matters sets a `tickRate`, the number of ticks in a second. The engine then applies the action `{ type: "tick" }` that often. In [Cog Catcher](../apps/demo), the demo, cogs fall a little on each of 30 ticks a second:

<!-- from: apps/demo/src/rules/cog_catcher.ts:147-152 -->
```ts
tickRate: 30,
initial: (seed: number): CogCatcherState => freshState(createRng(seed)),
apply(state: CogCatcherState, action: CogCatcherAction): CogCatcherEvent[] {
    switch (action.type) {
        case "tick":
            return state.phase === "playing" ? runTick(state) : [];
```

In each frame, the engine hands over the player's input, then runs the ticks that are due, then calls the `update` of the scenes. A frame may have no tick, one or several. After a long stall the engine drops ticks instead of running them all at once. While the game is paused there are no ticks, but frames go on.

To draw smooth movement between two ticks, `update` is given `frame.alpha`: how far time has moved from the last tick towards the next, from 0 up to 1.

To decide where something belongs, ask what it can do:

- If it can change the outcome, it belongs to the rules. A falling cog can be missed, so the rules move it.
- If it only changes how things look, it belongs to the view. The spin of the cog, the sparks and the shaking camera are all in the view.

A tick does not depend on a clock, so a test can count ticks: 30 calls of `host.tick()` are one second of Cog Catcher, and take far less than a second to run.

**The mistake this prevents:** moving things by a distance per frame, which makes a game harder on a faster screen.

More: `tickRate` in [Game structure](../README.md#game-structure).

## 3. Controls

The rest of the game never asks about a key. One file names what the player can do and lists the keys, buttons and touches that do it. The engine then reports the name:

<!-- from: templates/starter/src/control/controls.ts:8-14 -->
```ts
const controls = defineControls({
    contexts: { play: ["tap"] }, // a scene names the contexts whose actions work in it
    presets: {
        keyboard: [{ id: "standard", bindings: { tap: ["Space", "mouse:left", "touch"] } }],
        controller: [{ id: "standard", bindings: { tap: ["pad:south"] } }],
    },
});
```

`tap` here is an action of the controls: something the player pressed. The same file turns it into an action of the rules, as the two need not match. In Cog Catcher, `pause` opens a menu and never reaches the rules.

<!-- from: templates/starter/src/control/controls.ts:22-26 -->
```ts
function playInput(event: AppInputEvent, dispatch: (this: void, action: TapAction) => boolean): void {
    if (event.type === "actionPressed" && event.action === "tap") {
        dispatch({ type: "tap" });
    }
}
```

A **context** is a group of actions that are switched on together. The scene on top says which contexts work.

**The mistake this prevents:** checks for the space bar spread over the game, so that adding a controller, or letting the player choose keys, means finding them all.

More: [Controls](../README.md#controls).

## 4. Scenes

A **scene** is one screen or layer of the view, such as the play area, a menu or a pause box. It has its own nodes (the things it draws), handlers for events, and list of assets. The starter has one, `play`:

- `enter` runs when the scene appears, and builds what it shows from the state.
- `on` has a function for each event the scene reacts to.
- `update`, which the starter does not need, runs every frame.
- `exit` runs just before the scene goes. The engine then destroys everything the scene created, so `exit` only has to forget it:

<!-- from: templates/starter/src/view/play.ts:41-44 -->
```ts
// the engine destroys what the scene created
exit: () => {
    line = undefined;
},
```

You do not open and close scenes yourself. You write a `controller`, a function that answers which scenes should be showing now:

<!-- from: templates/starter/src/main.ts:15-16 -->
```ts
scenes: [play],
controller: () => ["play"], // the ids of the scenes to show, asked again as the game changes
```

The engine asks it after every action and every frame, compares the answer with what is showing, and enters and exits scenes to match. The list goes from the bottom up. Cog Catcher puts its pause menu over the game:

<!-- from: apps/demo/src/view/controller.ts:13-18 -->
```ts
if (screen === "game") {
    if (menuOpen) {
        return ["gameplay", "pause"];
    }
    return over ? ["gameplay", "gameover"] : ["gameplay"];
}
```

Only the top scene gets input. Those under it stay on the screen and still receive events, but their `update` stops.

**The mistake this prevents:** a game that is over while the screen still shows play. The screen follows from the state, so the two cannot drift apart. For the same reason `enter` must read the state, as a scene hears no events from before it entered.

More: [Writing a scene](../README.md#writing-a-scene).

## 5. The view tree

What a scene draws is made of **nodes**. A node has a position, a rotation, a scale and an opacity, and may draw a sprite (a picture) or a text. A node can have others under it, which move, fade and are destroyed with it. This is why it is called a tree.

<!-- from: templates/starter/src/view/play.ts:32-36 -->
```ts
enter: (ctx, state) => {
    setCamera(CENTRE); // so that positions are from the top left of the design size
    createSprite(ctx.world, { texture: ctx.assets.sprite, size: { x: 256, y: 256 }, position: { x: 640, y: 300 } });
    line = createText(ctx.world, { ...lineStyle(ctx.assets.font, state.taps), position: { x: 640, y: 520 } });
},
```

Each scene has two nodes to build under:

- `ctx.world` is for the game itself. It is seen through the **camera**, which you can move and zoom.
- `ctx.screen` is for what stays put, such as a score. It covers the window from its top left, and the camera does not move it.

Positions in the world are not in pixels of the window. You choose a **design size** once, and place things as if the window always had that size:

<!-- from: templates/starter/src/main.ts:12-12 -->
```ts
designSize: { width: 1280, height: 720 }, // scaled to fit any window
```

The engine scales that area to fit the window and centres it. `setCamera` says which point of the world is at the middle of it. The starter points it at (640, 360), half the design size, so (0, 0) is the top left corner and y grows downwards.

A node stays until you destroy it or its scene exits, so you make it once and then change it, as `setText` does with the line of text.

**The mistake this prevents:** a layout that is right only in the window you tested. In a window of another shape there is room left at two sides, where more of the world shows, so let a background reach past the design size.

More: [View tree](../README.md#view-tree). Menus, buttons and other widgets are described in [UI components](../README.md#ui-components) and [Widgets](../README.md#widgets).

## 6. Assets

An **asset** is a file the game loads: a picture, a font or a sound. It lives in `assets/` and is named by its path there, without the ending. A scene lists the assets it needs, each under a name of its own:

<!-- from: templates/starter/src/view/play.ts:28-31 -->
```ts
assets: {
    sprite: { texture: SPRITE },
    font: { font: "fonts/inter" }, // comes with the engine
},
```

`SPRITE` is `"sprites/cog"`, the file `assets/sprites/cog.png`. A texture is the picture a sprite draws. A name that is not in your `assets/` is looked for among the engine's own, which is where this font is.

Loading starts when the controller first asks for the scene. The scene enters once every asset on its list has loaded or failed, and the old scene stays on the screen meanwhile. In `enter` they are ready, as `ctx.assets.sprite` and `ctx.assets.font`. When the scene exits, its assets are released. A scene can name others in `preload`, so that theirs load early.

A picture that fails to load does not stop the game: a magenta and black pattern is drawn in its place, and the log says that an asset failed.

**The mistake this prevents:** loading a picture at the moment it is needed, so that the player sees a gap or a wait in the middle of play.

More: [Scripted apps](../README.md#scripted-apps) says where assets are looked up.

## 7. Tests

There are two kinds of test, and both rest on the split between rules, control and view.

A **rules test** plays the game in code. `GameHost` is what runs the rules in the real game too:

<!-- from: templates/starter/src/rules/taps.test.ts:11-16 -->
```ts
it("counts each tap", () => {
    const host = new GameHost(tapGame, 1); // 1 is the random seed, which these rules do not use
    host.dispatch({ type: "tap" }, 0);
    host.dispatch({ type: "tap" }, 0);
    expect(host.state).toEqual({ taps: 2 });
});
```

It needs no window, because the rules neither draw nor read input. It gives the same result every time, as long as the rules do not read the time or make random numbers of their own. `cogs test` rejects `Date` and `Math.random` in rules. Randomness comes from a generator kept in the state, which starts from the seed.

A **`.sim` file** is a list of input for the whole game, which needs nobody at the keyboard:

<!-- from: templates/starter/tests/smoke.sim:1-2 -->
```
# Input for the smoke test. Each line is a frame number and the action pressed on it.
30 tap
```

On Windows and macOS, `cogs test` runs the real game for 120 frames with this input, and fails if a script or the graphics report an error. The line names an action of the controls and not a key, so it still works when you change the keys. It does not check what is on the screen.

**The mistake this prevents:** rules that can only be checked by playing, so that nobody checks them.

More: [Script tests](../README.md#script-tests) and [the tests that `cogs test` runs](./USING.md#tests).

## 8. Where things go

| Folder | Holds | Described in |
| --- | --- | --- |
| `src/rules/` | the state, the actions, the events, and the tests of them | [Game structure](../README.md#game-structure), [Script tests](../README.md#script-tests) |
| `src/control/` | the keys and buttons, and what a press does | [Controls](../README.md#controls) |
| `src/view/` | the scenes, and all they draw and play | [Writing a scene](../README.md#writing-a-scene), [View tree](../README.md#view-tree) |
| `assets/` | pictures, fonts and sounds | [Scripted apps](../README.md#scripted-apps) |
| `tests/` | `smoke.sim`, the input for the automatic run | [Tests](./USING.md#tests) |

`src/main.ts` joins them, taking one thing from each folder of `src/`:

<!-- from: templates/starter/src/main.ts:5-7 -->
```ts
import { controls } from "./control/controls";
import { tapGame } from "./rules/taps";
import play from "./view/play";
```

The view and control may import the rules, but the rules import neither, and `cogs test` fails if they do.

**The mistake this prevents:** a rule that depends on the screen, which no test could then reach.

A bigger game will also want these:

- The player's settings and progress: [Settings and saved files](../README.md#settings-and-saved-files), kept by [Storage](../README.md#storage).
- Which menu is open, and other things the rules do not care about: [App state](../README.md#app-state).
- Tools for looking inside a running game: [Debug console](../README.md#debug-console).

[Using Cogs](./USING.md#layout) lists every file and folder a game can have.
