// defineControls and what follows from a player's choice of controls, as pure functions on plain
// data: no natives, so all of it runs in headless tests. The input service (app/input.ts) hands
// the result to the engine.

/** The kinds of device controls are chosen for: keyboard and mouse count as one. */
type ControlsDevice = "keyboard" | "controller";

/**
 * A preset's bindings by action, the first being the one a hint shows. A binding is an SDL
 * scancode name (a place on the keyboard, eg "Space", "A", "Left"), "mouse:left", "mouse:middle",
 * "mouse:right", "pad:south", "axis:left_x+", "touch" or "drag". An action left out has none.
 */
type ControlsBindings<Action extends string> = { readonly [Name in Action]?: readonly string[] };

/** A named set of bindings for one device. */
interface ControlsPreset<Action extends string = string> {
    /** What a selection stores, so do not change it once a game has shipped. */
    id: string;
    bindings: ControlsBindings<Action>;
}

/** Actions switched on and off together, eg the gameplay's. */
interface ControlsContext<Action extends string = string, Context extends string = string> {
    id: Context;
    actions: readonly Action[];
}

/** A game's controls, as defineControls returns them. */
interface Controls<Action extends string = string, Context extends string = string> {
    /** In id order. */
    readonly contexts: readonly ControlsContext<Action, Context>[];
    /** Each device's presets, its default first; a device given none has one that binds nothing. */
    readonly presets: Readonly<Record<ControlsDevice, readonly ControlsPreset<Action>[]>>;
}

/** What defineControls takes. */
interface ControlsDefinition<Contexts extends Readonly<Record<string, readonly string[]>>> {
    /** The actions of each context; an action belongs to exactly one. */
    contexts: Contexts;
    /** Each device's presets, the default first. */
    presets: Readonly<Partial<Record<ControlsDevice, readonly ControlsPreset<ControlsAction<NoInfer<Contexts>>>[]>>>;
}

/** The actions in a definition's contexts. */
type ControlsAction<Contexts extends Readonly<Record<string, readonly string[]>>> = Contexts[keyof Contexts][number];

/** The player's choice for one device: a preset, and the bindings that replace some of its own. */
interface ControlsDeviceSelection {
    preset: string;
    overrides: Readonly<Record<string, readonly string[]>>;
}

/** The player's choice of controls: small plain data, to be stored. */
type ControlsSelection = Readonly<Record<ControlsDevice, ControlsDeviceSelection>>;

/** One binding in force: a source that drives an action while its context is active. */
interface ControlsResolvedBinding {
    action: string;
    context: string;
    source: string;
}

const DEVICES: readonly ControlsDevice[] = ["keyboard", "controller"];
/** The engine's own context and the prefix of its actions. */
const UI_CONTEXT = "ui";
const NO_BINDINGS: readonly string[] = [];

/**
 * Defines a game's controls: its actions by context, and each device's named presets. A preset
 * that binds an action no context has is a compile error.
 *
 * @param definition - The contexts and presets.
 * @returns The controls, for startGame.
 *
 * @example
 * ```ts
 * import { defineControls } from "@cogs/engine";
 *
 * export const controls = defineControls({
 *     contexts: { play: ["left", "right"], menu: ["pause"] },
 *     presets: {
 *         keyboard: [{ id: "standard", bindings: { left: ["Left", "A"], right: ["Right", "D"], pause: ["P"] } }],
 *         controller: [{ id: "standard", bindings: { left: ["pad:dpad_left"], right: ["pad:dpad_right"], pause: ["pad:start"] } }],
 *     },
 * });
 * ```
 */
function defineControls<const Contexts extends Readonly<Record<string, readonly string[]>>>(
    definition: ControlsDefinition<Contexts>,
): Controls<ControlsAction<Contexts>, keyof Contexts & string> {
    type Action = ControlsAction<Contexts>;
    const owners = new Map<string, string>();
    const contexts: ControlsContext<Action, keyof Contexts & string>[] = [];
    // sorted, as Lua gives a table's keys in a different order each run
    for (const id of Object.keys(definition.contexts).sort()) {
        const actions: readonly Action[] = definition.contexts[id] ?? [];
        if (id === UI_CONTEXT) {
            throw new Error(`defineControls: the "${UI_CONTEXT}" context is the engine's`);
        }
        for (const action of actions) {
            const owner = owners.get(action);
            if (owner !== undefined) {
                throw new Error(`defineControls: "${action}" is in both "${owner}" and "${id}"`);
            }
            if (action.startsWith(`${UI_CONTEXT}.`)) {
                throw new Error(`defineControls: "${action}" names an engine action`);
            }
            owners.set(action, id);
        }
        contexts.push({ id, actions });
    }
    const presetsFor = (device: ControlsDevice): readonly ControlsPreset<Action>[] => {
        const presets = definition.presets[device] ?? [];
        return presets.length > 0 ? presets : [{ id: "none", bindings: {} }];
    };
    return { contexts, presets: { keyboard: presetsFor("keyboard"), controller: presetsFor("controller") } };
}

/**
 * Returns the selection a new player starts with: each device's default preset, unchanged.
 *
 * @param controls - The game's controls.
 */
function defaultControls(controls: Controls): ControlsSelection {
    const chosen = (device: ControlsDevice): ControlsDeviceSelection => ({ preset: controls.presets[device][0]?.id ?? "", overrides: {} });
    return { keyboard: chosen("keyboard"), controller: chosen("controller") };
}

/**
 * Returns a stored choice as far as it still holds: a device whose preset or any of whose changed
 * actions the game no longer has goes back to its default preset, and so does one that is unreadable.
 *
 * @param controls - The game's controls.
 * @param stored - What was stored, if anything.
 */
function restoreControls(controls: Controls, stored: unknown): ControlsSelection {
    const defaults = defaultControls(controls);
    if (typeof stored !== "object" || stored === null) {
        return defaults;
    }
    const chosen = (device: ControlsDevice): ControlsDeviceSelection => {
        const candidate = (stored as Partial<Record<ControlsDevice, unknown>>)[device];
        return isCurrentSelection(controls, device, candidate) ? candidate : defaults[device];
    };
    return { keyboard: chosen("keyboard"), controller: chosen("controller") };
}

/**
 * Returns whether a stored value is a choice for a device that names only what the game has.
 *
 * @param controls - The game's controls.
 * @param device - The device.
 * @param value - The stored value.
 */
function isCurrentSelection(controls: Controls, device: ControlsDevice, value: unknown): value is ControlsDeviceSelection {
    if (typeof value !== "object" || value === null) {
        return false;
    }
    const { preset, overrides } = value as { preset?: unknown; overrides?: unknown };
    if (!controls.presets[device].some((candidate) => candidate.id === preset) || typeof overrides !== "object" || overrides === null) {
        return false;
    }
    return Object.entries(overrides).every(
        ([action, bindings]) =>
            controls.contexts.some((context) => context.actions.includes(action)) &&
            Array.isArray(bindings) &&
            bindings.every((binding) => typeof binding === "string"),
    );
}

/**
 * Returns the bindings an action has on a device: the player's own, else the preset's. A preset
 * the game no longer has counts as the default one.
 *
 * @param controls - The game's controls.
 * @param selection - The player's choice.
 * @param device - The device.
 * @param action - The action's name.
 */
function controlsBindings(controls: Controls, selection: ControlsSelection, device: ControlsDevice, action: string): readonly string[] {
    return selection[device].overrides[action] ?? presetBindings(controls, selection, device, action);
}

/**
 * Returns the bindings the chosen preset gives an action, whatever the overrides.
 *
 * @param controls - The game's controls.
 * @param selection - The player's choice.
 * @param device - The device.
 * @param action - The action's name.
 */
function presetBindings(controls: Controls, selection: ControlsSelection, device: ControlsDevice, action: string): readonly string[] {
    const presets = controls.presets[device];
    const preset = presets.find((candidate) => candidate.id === selection[device].preset) ?? presets[0];
    return preset?.bindings[action] ?? NO_BINDINGS;
}

/**
 * Works out every binding in force for a selection, on both devices. Overrides of actions the
 * game no longer has are left out.
 *
 * @param controls - The game's controls.
 * @param selection - The player's choice.
 */
function resolveControls(controls: Controls, selection: ControlsSelection): ControlsResolvedBinding[] {
    const resolved: ControlsResolvedBinding[] = [];
    for (const context of controls.contexts) {
        for (const action of context.actions) {
            for (const device of DEVICES) {
                for (const source of controlsBindings(controls, selection, device, action)) {
                    resolved.push({ action, context: context.id, source });
                }
            }
        }
    }
    return resolved;
}

/**
 * Returns whether a binding is one the player can change; touch and drags never are.
 *
 * @param binding - The binding.
 */
function rebindable(binding: string): boolean {
    return binding !== "touch" && binding !== "drag";
}

/**
 * Returns the device a rebindable binding is on.
 *
 * @param binding - The binding.
 */
function bindingDevice(binding: string): ControlsDevice {
    return binding.startsWith("pad:") || binding.startsWith("axis:") ? "controller" : "keyboard";
}

/**
 * Gives an action a new binding on a device, in place of one it has. When another action in the
 * same context has the new binding there, the two swap; when this action already has it in another
 * slot, the slots swap. Throws for touch, a drag, or a binding on the other device.
 *
 * @param controls - The game's controls.
 * @param selection - The player's choice, which is left as it is.
 * @param device - The device.
 * @param action - The action to rebind.
 * @param binding - The new binding, eg from input.capture.
 * @param slot - Which of the action's bindings to replace, not counting touch and drags; past the
 *     last adds one.
 * @returns The new choice.
 */
function rebindControls<Action extends string>(
    controls: Controls<Action>,
    selection: ControlsSelection,
    device: ControlsDevice,
    action: NoInfer<Action>,
    binding: string,
    slot = 0,
): ControlsSelection {
    if (!rebindable(binding) || bindingDevice(binding) !== device) {
        throw new Error(`rebindControls: "${binding}" cannot be bound on the ${device}`);
    }
    const current = controlsBindings(controls, selection, device, action);
    const replaced = current.filter((candidate) => rebindable(candidate))[slot];
    if (replaced === binding) {
        return selection;
    }
    // every place the new binding is takes the old one, or closes up when there was none
    const swapOut = (bindings: readonly string[]): string[] =>
        bindings.flatMap((candidate) => (candidate !== binding ? [candidate] : replaced !== undefined ? [replaced] : []));
    const changes = new Map<string, readonly string[]>();
    const neighbours: readonly string[] = controls.contexts.find((context) => context.actions.includes(action))?.actions ?? [];
    for (const other of neighbours) {
        const theirs = controlsBindings(controls, selection, device, other);
        if (other !== action && theirs.includes(binding)) {
            changes.set(other, swapOut(theirs));
        }
    }
    const own =
        replaced === undefined
            ? [...swapOut(current), binding]
            : current.map((candidate) => (candidate === replaced ? binding : candidate === binding ? replaced : candidate));
    changes.set(action, own);

    const overrides: Record<string, readonly string[]> = { ...selection[device].overrides };
    for (const [changed, bindings] of changes) {
        const preset = presetBindings(controls, selection, device, changed);
        if (bindings.length === preset.length && bindings.every((candidate, index) => candidate === preset[index])) {
            delete overrides[changed];
        } else {
            overrides[changed] = bindings;
        }
    }
    return { ...selection, [device]: { preset: selection[device].preset, overrides } };
}

/**
 * Returns whether the player has changed a device's preset, so it shows as Custom.
 *
 * @param selection - The player's choice.
 * @param device - The device.
 */
function controlsAreCustom(selection: ControlsSelection, device: ControlsDevice): boolean {
    return Object.keys(selection[device].overrides).length > 0;
}

/**
 * Puts a device back to its default preset with no changes; the other device keeps its own.
 *
 * @param controls - The game's controls.
 * @param selection - The player's choice, which is left as it is.
 * @param device - The device to reset.
 * @returns The new choice.
 */
function resetControls(controls: Controls, selection: ControlsSelection, device: ControlsDevice): ControlsSelection {
    return { ...selection, [device]: defaultControls(controls)[device] };
}

export {
    controlsAreCustom,
    controlsBindings,
    defaultControls,
    defineControls,
    rebindable,
    rebindControls,
    resetControls,
    resolveControls,
    restoreControls,
};
export type {
    Controls,
    ControlsBindings,
    ControlsContext,
    ControlsDefinition,
    ControlsDevice,
    ControlsDeviceSelection,
    ControlsPreset,
    ControlsResolvedBinding,
    ControlsSelection,
};
