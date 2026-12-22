// The game-over panel: a scene of its own, so keys and controllers reach its button.

import { defineScene } from "@cogs/engine";
import { h, useGameState } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";
import { Label } from "@cogs/engine/widgets/label";

import { bestScore, gameOverInput } from "../control";
import { cogCatcherGame } from "../rules/cog_catcher";
import type { CogCatcherState } from "../rules/cog_catcher";
import { MenuPanel, Screen, themed } from "./screen";
import t from "./strings";

function GameOver(props: { best: number; onRestart: (this: void) => void }): UiNode {
    const score = useGameState((state: CogCatcherState) => state.score);
    return (
        <Screen>
            <MenuPanel title={t("gameOver")}>
                <Label variant="heading" textAlign="centre">{t("score", { score })}</Label>
                <Label color="textMuted" textAlign="centre">{t("best", { score: props.best })}</Label>
                <Button label={t("playAgain")} width="100%" onPress={props.onRestart} autoFocus />
            </MenuPanel>
        </Screen>
    );
}

const gameOver = defineScene(cogCatcherGame, {
    id: "gameover",
    contexts: ["pausing", "ui"],
    enter: (ctx) => {
        ctx.mount(themed(<GameOver best={bestScore()} onRestart={() => ctx.dispatch({ type: "restart" })} />));
    },
    input: (ctx, event) => gameOverInput(event, (action) => ctx.dispatch(action)),
});

export default gameOver;
