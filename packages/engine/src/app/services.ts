// The engine services a game reaches while it runs: assets, audio, the game clock and the platform.
// Each is a plain object of functions over cogs_native.

/** The engine's handle types, branded so one kind cannot be passed for another. */
type NodeHandle = cogs_native.NodeHandle;
type TweenHandle = cogs_native.TweenHandle;
type TextureHandle = cogs_native.TextureHandle;
type FontHandle = cogs_native.FontHandle;
type SoundHandle = cogs_native.SoundHandle;
type AssetScopeHandle = cogs_native.AssetScopeHandle;
type VoiceHandle = cogs_native.VoiceHandle;

/** What only some platforms can do. */
type PlatformFeature = cogs_native.PlatformFeature;

/** How far a scope's loads have got, counting each asset once. */
interface AssetsProgress {
    total: number;
    ready: number;
    failed: number;
    loading: number;
}

/**
 * Loads textures, fonts and sounds by path (without extension, eg "sprites/cog") into scopes. An
 * asset stays loaded while any scope holds it; until it is ready a placeholder stands in.
 *
 * @example
 * ```ts
 * import { assets } from "@cogs/engine";
 *
 * const cog = assets.loadTexture("sprites/cog");
 * if (assets.state(cog) === "ready") {
 *     log("loaded");
 * }
 * ```
 */
const assets = {
    /** The scope that holds assets for the whole run. */
    globalScope(): AssetScopeHandle {
        return cogs_native.asset_scope("global");
    },
    /** The engine's shared scene scope. */
    sceneScope(): AssetScopeHandle {
        return cogs_native.asset_scope("scene");
    },
    /** A new, empty scope, held until released. */
    createScope(): AssetScopeHandle {
        return cogs_native.asset_create_scope();
    },
    /**
     * Drops every reference the scope holds; a created scope is then gone.
     *
     * @param scope - The scope.
     */
    releaseScope(scope: AssetScopeHandle): void {
        cogs_native.asset_release_scope(scope);
    },
    /**
     * Loads a texture from the path's .png.
     *
     * @param path - The asset's path within the assets folder, without extension.
     * @param scope - Who holds it; the global scope by default.
     */
    loadTexture(path: string, scope: AssetScopeHandle = cogs_native.asset_scope("global")): TextureHandle {
        return cogs_native.asset_load_texture(path, scope);
    },
    /**
     * Loads an MSDF font from the path's .json and .png.
     *
     * @param path - The asset's path within the assets folder, without extension.
     * @param scope - Who holds it; the global scope by default.
     */
    loadFont(path: string, scope: AssetScopeHandle = cogs_native.asset_scope("global")): FontHandle {
        return cogs_native.asset_load_font(path, scope);
    },
    /**
     * Loads a sound from the path's .wav or .ogg.
     *
     * @param path - The asset's path within the assets folder, without extension.
     * @param scope - Who holds it; the global scope by default.
     */
    loadSound(path: string, scope: AssetScopeHandle = cogs_native.asset_scope("global")): SoundHandle {
        return cogs_native.asset_load_sound(path, scope);
    },
    /**
     * Returns where an asset's load has got.
     *
     * @param asset - A texture, font or sound.
     */
    state(asset: TextureHandle | FontHandle | SoundHandle): cogs_native.AssetState {
        return cogs_native.asset_state(asset);
    },
    /**
     * Returns a ready texture's size in pixels, or 0 by 0 before then.
     *
     * @param texture - The texture.
     */
    textureSize(texture: TextureHandle): { width: number; height: number } {
        const [width, height] = cogs_native.asset_texture_size(texture);
        return { width, height };
    },
    /**
     * Returns how far a scope's loads have got.
     *
     * @param scope - The scope.
     */
    progress(scope: AssetScopeHandle): AssetsProgress {
        const [total, ready, failed, loading] = cogs_native.asset_scope_progress(scope);
        return { total, ready, failed, loading };
    },
};

/**
 * Plays sounds. Each play is a voice, which ends by itself when the sound does.
 *
 * @example
 * ```ts
 * import { assets, audio } from "@cogs/engine";
 *
 * const click = assets.loadSound("audio/click");
 * audio.play(click, 0.5);
 * ```
 */
const audio = {
    /**
     * Starts a sound; returns 0 when it cannot play, eg with no audio device.
     *
     * @param sound - The sound, once ready.
     * @param volume - 1 plays it as decoded.
     */
    play(sound: SoundHandle, volume = 1): VoiceHandle | 0 {
        return cogs_native.audio_play(sound, volume);
    },
    /**
     * Stops a voice; one that has ended is left alone.
     *
     * @param voice - The voice.
     */
    stop(voice: VoiceHandle | 0): void {
        cogs_native.audio_stop(voice);
    },
    /**
     * Returns whether a voice is still playing.
     *
     * @param voice - The voice.
     */
    playing(voice: VoiceHandle | 0): boolean {
        return cogs_native.audio_playing(voice);
    },
};

/**
 * The game clock: ticks run only while no pause reason holds, and the time scale multiplies real
 * time before it becomes ticks. Tweens and the view keep running on real
 * time, but for the "debug" reason, under which tweens move only with the ticks stepped.
 *
 * @example
 * ```ts
 * import { clock } from "@cogs/engine";
 *
 * clock.pause("menu");
 * clock.setTimeScale(0.5);
 * ```
 */
const clock = {
    /**
     * Holds a pause reason.
     *
     * @param reason - Why the game is paused.
     */
    pause(reason: cogs_native.PauseReason): void {
        cogs_native.clock_pause(reason);
    },
    /**
     * Lifts a pause reason; the game runs once none holds.
     *
     * @param reason - The reason to lift.
     */
    resume(reason: cogs_native.PauseReason): void {
        cogs_native.clock_resume(reason);
    },
    /**
     * Returns whether any reason holds, or the given one.
     *
     * @param reason - One reason to ask about.
     */
    paused(reason?: cogs_native.PauseReason): boolean {
        return cogs_native.clock_paused(reason);
    },
    /** While paused, runs exactly one tick next frame. */
    step(): void {
        cogs_native.clock_step();
    },
    /** Returns the time scale: 1 is real time, 0.5 half speed. */
    timeScale(): number {
        return cogs_native.clock_time_scale();
    },
    /**
     * Sets the time scale; 0 runs no ticks without counting as paused.
     *
     * @param scale - 1 is real time, 0.5 half speed.
     */
    setTimeScale(scale: number): void {
        cogs_native.clock_set_time_scale(scale);
    },
    /** Returns the unscaled, unpaused real seconds of play. */
    playTime(): number {
        return cogs_native.clock_play_time();
    },
};

/**
 * What the player's platform can do.
 *
 * @example
 * ```ts
 * import { platform } from "@cogs/engine";
 *
 * const showQuit = platform.supports("quit");
 * ```
 */
const platform = {
    /**
     * Returns whether to offer the player a feature: a web page cannot quit, eg.
     *
     * @param feature - The feature.
     */
    supports(feature: cogs_native.PlatformFeature): boolean {
        return cogs_native.app_supports(feature);
    },
};

export { assets, audio, clock, platform };
export type {
    AssetScopeHandle,
    AssetsProgress,
    FontHandle,
    NodeHandle,
    PlatformFeature,
    SoundHandle,
    TextureHandle,
    TweenHandle,
    VoiceHandle,
};
