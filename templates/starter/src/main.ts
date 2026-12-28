// The game's entry: hands the rules, the controls and the scenes to the engine.

import { startGame } from "@cogs/engine";

import { controls } from "./control/controls";
import { tapGame } from "./rules/taps";
import play from "./view/play";

startGame({
    id: "{{name}}", // the folder the player's files are kept in: do not change it after a release
    title: "{{title}}",
    designSize: { width: 1280, height: 720 }, // scaled to fit any window
    controls,
    game: tapGame,
    scenes: [play],
    controller: () => ["play"], // the ids of the scenes to show, asked again as the game changes
});
