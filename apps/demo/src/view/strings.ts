// Every word the demo shows.

import { defineStrings } from "@cogs/engine/widgets/strings";

const { t } = defineStrings({
    title: "Cog Catcher",
    start: "Press Space or tap to start",
    best: "Best {score}",
    play: "Play",
    settings: "Settings",
    quit: "Quit",
    controls: "Controls",
    back: "Back",
    score: "Score {score}",
    lives: "Lives",
    pauseHint: "Press {button} to pause",
    paused: "Paused",
    resume: "Resume",
    quitToMenu: "Quit to menu",
    gameOver: "Game over",
    playAgain: "Play again",
});

export default t;
