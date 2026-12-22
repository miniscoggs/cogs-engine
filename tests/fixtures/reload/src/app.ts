// The hot reload fixture's app: one scene that draws a number of sprites and counts its visits in
// its view memory, and the functions the C++ tests call to read what happened.

import { createSprite, defineScene, startGame } from "@cogs/engine";

import type { makeReloadGame } from "./game";

/** One version of the fixture: its rules and how many sprites its scene draws. */
interface ReloadAppOptions {
    version: number;
    game: ReturnType<typeof makeReloadGame>;
    sprites: number;
}

/**
 * Starts one version of the fixture and returns the functions its entry file exports.
 *
 * @param options - The version.
 */
function startReloadApp(options: ReloadAppOptions) {
    let lastVisits = 0;
    const play = defineScene(options.game, {
        id: "play",
        assets: { cog: { texture: "sprites/cog" } },
        transition: { kind: "fade", duration: 0.5 },
        viewMemory: () => ({ visits: 0 }),
        enter: (ctx) => {
            ctx.memory.visits++;
            lastVisits = ctx.memory.visits;
            for (let index = 0; index < options.sprites; index++) {
                createSprite(ctx.world, { texture: ctx.assets.cog, size: { x: 8, y: 8 } });
            }
        },
    });
    const app = startGame({
        id: "reload-fixture",
        title: `Reload fixture v${tostring(options.version)}`,
        designSize: { width: 64, height: 64 },
        game: options.game,
        seed: 11,
        scenes: [play],
        controller: () => ["play"],
    });
    return {
        version: (): number => options.version,
        count: (): number => app.state.count,
        ticks: (): number => app.state.ticks,
        add: (amount: number): boolean => app.dispatch({ type: "add", amount }),
        visits: (): number => lastVisits,
        scenes: (): string => app.scenes?.stackIds.join(",") ?? "",
    };
}

export { startReloadApp };
