// Cog Catcher's entry: starts the game with its scenes, the app's screens and its key bindings.

import { log, startGame } from "@cogs/engine";

import { bestScore, controls, loadRecords, onQuit, recordScore, screens, settings } from "./control";
import { cogCatcherGame } from "./rules/cog_catcher";
import { DESIGN_SIZE } from "./view/layout";
import { controlsScreen, gameOver, gameplay, menu, pause, sceneStack, settingsScreen, splash } from "./view";

startGame({
    id: "cog-catcher",
    title: "Cog Catcher",
    designSize: DESIGN_SIZE,
    controls,
    settings,
    app: screens,
    game: cogCatcherGame,
    scenes: [splash, menu, settingsScreen, controlsScreen, gameplay, pause, gameOver],
    start: (app) => {
        loadRecords();
        // what was saved, for a scripted run to check across launches
        log(`cog catcher: best score ${tostring(bestScore())}, ui scale ${tostring(settings.get("ui.scale"))}`);
        onQuit(() => app.quit());
    },
    // here rather than in a scene, as it holds whichever is on top
    input: (_app, event) => {
        if (event.type === "gamepadDisconnected") {
            screens.dispatch({ type: "openMenu" });
        }
    },
    gameEvent: (_app, stamped) => {
        // the log lines show a scripted run the rounds it played
        if (stamped.event.type === "gameOver") {
            recordScore(stamped.event.score);
            log(`cog catcher: game over, score ${tostring(stamped.event.score)}`);
        } else if (stamped.event.type === "gameRestarted") {
            log("cog catcher: new game");
        }
    },
    controller: (app) => sceneStack(screens.state, app.state.phase === "over"),
    recover: () => {
        screens.dispatch({ type: "recover" });
    },
});
