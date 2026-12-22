// Cog Catcher's entry: starts the game with its scenes, the app's screens and its key bindings.

import { log, startGame } from "@cogs/engine";

import { controls, screens, startScreens } from "./control";
import { cogCatcherGame } from "./rules/cog_catcher";
import { DESIGN_SIZE, fitDesignFrames } from "./view/layout";
import { gameplay, pause, sceneStack, splash } from "./view";

startGame({
    id: "cog-catcher",
    title: "Cog Catcher",
    designSize: DESIGN_SIZE,
    controls,
    game: cogCatcherGame,
    scenes: [splash, gameplay, pause],
    start: (app) => startScreens(app.host.ticks > 0),
    // here rather than in the scenes, as one under the pause menu sees no input
    input: (_app, event) => {
        if (event.type === "resize") {
            fitDesignFrames();
        }
    },
    // a scripted run's output shows the rounds it played
    gameEvent: (_app, stamped) => {
        if (stamped.event.type === "gameOver") {
            log(`cog catcher: game over, score ${tostring(stamped.event.score)}`);
        } else if (stamped.event.type === "gameRestarted") {
            log("cog catcher: new game");
        }
    },
    controller: () => sceneStack(screens),
});
