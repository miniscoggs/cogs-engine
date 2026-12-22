// Settings: the player's preferences, typed by their defaults and saved by themselves. The engine
// owns three, which it applies, and keeps the player's choice of controls in the same file.

import { guarded } from "../errors/guarded";
import { restoreControls } from "../controls/controls";
import type { Controls, ControlsSelection } from "../controls";
import { checkPlain } from "../game";
import { definePersisted } from "../storage";
import type { PersistedFile, PersistedOutcome } from "../storage";
import { useStore } from "../ui/hooks";
import type { UiStore } from "../ui/stores";
import { input, watchControls } from "./input";

type SettingsValue = boolean | number | string;

/** The settings the engine applies, in every game that has settings. */
type SettingsEngineValues = {
    /** 0 to 1, over every sound; 1 by default. */
    "audio.masterVolume": number;
    /** 0.75 to 1.5, on top of the display's own scale; 1 by default. */
    "ui.scale": number;
    /** False by default. Offer it only where platform.supports("fullscreen"). */
    "display.fullscreen": boolean;
};

/** A game's settings: the engine's and its own. */
type SettingsValues<Own> = {
    // a default of true would otherwise allow only true
    [Key in Exclude<keyof Own, keyof SettingsEngineValues>]: Own[Key] extends boolean ? boolean : Own[Key];
} & SettingsEngineValues;

/** What {@link defineSettings} is given. */
interface SettingsDefinition<Own extends Readonly<Record<string, SettingsValue>>> {
    /** The version of the settings' meaning, an integer. Adding or removing one needs no new version. */
    schema: number;
    /** The game's settings and their first values, and any of the engine's to start elsewhere. */
    defaults: Own & Partial<SettingsEngineValues>;
}

/** What startGame needs of a game's settings, whatever their types. */
interface SettingsLink {
    /** What components read the settings from. */
    readonly store: UiStore;
    /** Reads the file and puts the engine's settings and the controls in force. */
    load(controls: Controls | undefined): void;
    /** Sets what to call after each change. */
    connect(changed: (this: void) => void): void;
    /** Counts real seconds towards the next save. */
    update(delta: number): void;
    /** Saves now what is waiting to be, if anything is. */
    flush(): void;
}

/** The file's contents. */
interface SettingsData {
    values: Readonly<Record<string, SettingsValue>>;
    controls?: ControlsSelection;
}

const SAVE_DELAY = 0.5; // seconds after the last change, so dragging a slider writes once

const ENGINE_DEFAULTS: SettingsEngineValues = { "audio.masterVolume": 1, "ui.scale": 1, "display.fullscreen": false };

const ENGINE_APPLY: { readonly [Key in keyof SettingsEngineValues]: (this: void, value: SettingsEngineValues[Key]) => void } = {
    "audio.masterVolume": (volume) => {
        cogs_native.audio_set_master_volume(volume);
    },
    "ui.scale": (scale) => {
        cogs_native.ui_set_scale(scale);
    },
    "display.fullscreen": (fullscreen) => {
        cogs_native.app_set_fullscreen(fullscreen);
    },
};

/**
 * Has the engine follow a setting if it is one of its own.
 *
 * @param key - Any setting.
 * @param value - Its value, of the setting's type.
 */
function applyEngineSetting(key: string, value: SettingsValue): void {
    const apply = (ENGINE_APPLY as Readonly<Record<string, (this: void, value: SettingsValue) => void>>)[key];
    apply?.(value);
}

/** A game's settings, as {@link defineSettings} makes them. */
class Settings<Own extends Readonly<Record<string, SettingsValue>>> implements SettingsLink {
    readonly store: UiStore<SettingsValues<Own>> = { read: () => this.values as SettingsValues<Own> };
    private readonly values: Record<string, SettingsValue>;
    private readonly file: PersistedFile<SettingsData>;
    private loadOutcome: PersistedOutcome | undefined;
    private hasControls = false;
    private changed: ((this: void) => void) | undefined;
    /** Seconds until the save, while one is waiting. */
    private untilSave: number | undefined;

    /**
     * Makes the settings with their defaults; startGame loads them.
     *
     * @param definition - The settings.
     */
    constructor(definition: SettingsDefinition<Own>) {
        this.values = { ...ENGINE_DEFAULTS, ...definition.defaults };
        this.file = definePersisted<SettingsData>({ kind: "settings", name: "settings", schema: definition.schema, defaults: { values: {} } });
    }

    /** How loading went, so a game can tell the player when their settings were lost; nothing before startGame. */
    get outcome(): PersistedOutcome | undefined {
        return this.loadOutcome;
    }

    /**
     * Returns a setting; its default before startGame.
     *
     * @param key - The setting.
     */
    get<Key extends keyof SettingsValues<Own> & string>(key: Key): SettingsValues<Own>[Key] {
        return this.store.read()[key];
    }

    /**
     * Changes a setting, which takes effect at once and is saved half a second after the last change.
     * Throws before startGame.
     *
     * @param key - The setting.
     * @param value - Its new value.
     */
    set<Key extends keyof SettingsValues<Own> & string>(key: Key, value: SettingsValues<Own>[Key]): void {
        if (this.loadOutcome === undefined) {
            throw new Error(`settings: "${key}" is set before startGame has loaded the settings`);
        }
        checkPlain(value, key);
        if (this.values[key] === value) {
            return;
        }
        this.values[key] = value;
        applyEngineSetting(key, value);
        this.scheduleSave();
        this.changed?.();
    }

    /**
     * Reads a setting in a component, which renders again when it changes.
     *
     * @param key - The setting, the same one every render.
     */
    useSetting<Key extends keyof SettingsValues<Own> & string>(key: Key): SettingsValues<Own>[Key] {
        return useStore("useSetting", this.store, (values) => values[key]);
    }

    load(controls: Controls | undefined): void {
        const { data, outcome } = this.file.load();
        this.loadOutcome = outcome;
        for (const key of Object.keys(this.values)) {
            // the player may have edited the file
            const stored = typeof data.values === "object" ? data.values[key] : undefined;
            if (stored !== undefined && typeof stored === typeof this.values[key]) {
                this.values[key] = stored;
            }
        }
        for (const key of Object.keys(ENGINE_DEFAULTS)) {
            const value = this.values[key];
            if (value !== undefined) {
                applyEngineSetting(key, value);
            }
        }
        this.hasControls = controls !== undefined;
        if (controls !== undefined) {
            const [failure] = cogs_native.guard(() => {
                input.apply(restoreControls(controls, data.controls));
            });
            if (failure !== undefined) {
                cogs_native.log(`settings: the saved controls cannot be used, so the default ones are: ${failure}`);
            }
        }
        watchControls(() => {
            this.scheduleSave();
        });
    }

    connect(changed: (this: void) => void): void {
        this.changed = changed;
    }

    update(delta: number): void {
        if (this.untilSave === undefined) {
            return;
        }
        this.untilSave -= delta;
        if (this.untilSave <= 0) {
            this.flush();
        }
    }

    flush(): void {
        if (this.untilSave === undefined) {
            return;
        }
        this.untilSave = undefined;
        guarded("settings", () => {
            this.file.save({ values: this.values, controls: this.hasControls ? input.selection() : undefined });
        });
    }

    /** Has the settings saved once nothing has changed for a while. */
    private scheduleSave(): void {
        this.untilSave = SAVE_DELAY;
    }
}

/**
 * Defines a game's settings: its own, typed by their defaults, beside the engine's
 * `audio.masterVolume`, `ui.scale` and `display.fullscreen`. Give them to startGame as `settings`,
 * which loads them before anything is drawn. They save themselves, along with the player's controls.
 *
 * @param definition - The schema version and the defaults.
 * @returns The settings.
 *
 * @example
 * ```ts
 * import { defineSettings } from "@cogs/engine";
 *
 * export const settings = defineSettings({ schema: 1, defaults: { "hud.showTimer": true } });
 *
 * settings.set("audio.masterVolume", 0.5);
 * const showTimer = settings.get("hud.showTimer");
 * ```
 */
function defineSettings<Own extends Readonly<Record<string, SettingsValue>>>(definition: SettingsDefinition<Own>): Settings<Own> {
    return new Settings(definition);
}

export { defineSettings, Settings };
export type { SettingsDefinition, SettingsEngineValues, SettingsLink, SettingsValue, SettingsValues };
