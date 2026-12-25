// The input service: held actions, the controls in force, capturing a new binding, and what to
// show the player for an action. startGame installs the game's controls into it.

import { controlsBindings, defaultControls, rebindable, resolveControls } from "../controls/controls";
import type { Controls, ControlsDevice, ControlsSelection } from "../controls";
import { useStore } from "../ui/hooks";
import { checkStore } from "../ui/root";
import type { UiStore } from "../ui/stores";
import { inputOpen } from "./hooks";

/** What the player used last; keyboard and mouse count as one. */
type InputDevice = cogs_native.InputDevice;

/** Called when a capture ends: with the binding, or with nothing when it was cancelled. */
type InputCaptureDone = (this: void, binding: string | undefined) => void;

let installed: { controls: Controls; selection: ControlsSelection } | undefined;
let captureDone: InputCaptureDone | undefined;
let watcher: ((this: void) => void) | undefined;
let applied = 0; // counts choices put in force

/** What a label depends on: the device used last and the bindings in force. */
const labelStore: UiStore<string> = { read: () => `${cogs_native.input_device()} ${applied}` };
const wholeState = (state: string): string => state;

/** What to show for the engine's own menu actions, which are the same in every game. */
const UI_BINDINGS: Readonly<Record<string, Readonly<Record<ControlsDevice, string>>>> = {
    "ui.confirm": { keyboard: "Space", controller: "pad:south" },
    "ui.cancel": { keyboard: "Escape", controller: "pad:east" },
};

/**
 * Input as it is now; presses and releases arrive as events instead. The controls are those
 * startGame was given, on their default presets until apply changes them.
 *
 * @example
 * ```ts
 * import { input, rebindControls } from "@cogs/engine";
 *
 * if (input.held("left")) {
 *     log("moving left");
 * }
 * input.capture("keyboard", (binding) => {
 *     if (binding !== undefined) {
 *         input.apply(rebindControls(controls, input.selection(), "keyboard", "left", binding));
 *     }
 * });
 * ```
 */
const input = {
    /**
     * Returns whether an action is held now.
     *
     * @param action - The action's name.
     */
    held(action: string): boolean {
        return inputOpen() && cogs_native.input_held(action);
    },
    /**
     * Puts the player's choice of controls in force. Anything held lets go without an event, and
     * counts again once pressed again.
     *
     * @param selection - The choice, eg from rebindControls or a settings file.
     */
    apply(selection: ControlsSelection): void {
        const current = requireInstalled();
        cogs_native.input_set_bindings(resolveControls(current.controls, selection));
        current.selection = selection;
        applied++;
        watcher?.();
    },
    /** Returns the player's choice of controls in force. */
    selection(): ControlsSelection {
        return requireInstalled().selection;
    },
    /**
     * Takes the next press on a device as a binding instead of an action; every other device works
     * on, eg to press Cancel. Cancels a capture already waiting.
     *
     * @param device - The device to listen to.
     * @param done - Called once, with the binding or, when cancelled, nothing.
     */
    capture(device: ControlsDevice, done: InputCaptureDone): void {
        endCapture(undefined);
        captureDone = done;
        cogs_native.input_capture(device);
    },
    /** Gives up the capture that is waiting, if any. */
    cancelCapture(): void {
        endCapture(undefined);
    },
    /**
     * Returns what to show for an action on the device used last: its first binding there, as the
     * player's keyboard layout or controller names it. Nothing on touch, or when it has none.
     *
     * @param action - One of the controls' actions, "ui.confirm" or "ui.cancel".
     */
    label(action: string): string | undefined {
        const device = cogs_native.input_device();
        if (device === "touch") {
            return undefined;
        }
        const own = installed === undefined ? [] : controlsBindings(installed.controls, installed.selection, device, action);
        const binding = UI_BINDINGS[action]?.[device] ?? own.find((candidate) => rebindable(candidate));
        return binding === undefined ? undefined : cogs_native.input_label(binding);
    },
    /**
     * Returns what to show for one binding, as the player's keyboard layout or controller names it.
     *
     * @param binding - The binding, eg from controlsBindings.
     */
    bindingLabel(binding: string): string {
        return cogs_native.input_label(binding);
    },
    /** Returns the device the player used last. */
    device(): InputDevice {
        return cogs_native.input_device();
    },
};

/** Has the components showing a label render again if it may have changed; the app calls this once a frame. */
function checkInputLabels(): void {
    checkStore(labelStore);
}

/**
 * {@link input}.label for a component, which renders again when the device or the bindings change.
 *
 * @param action - One of the controls' actions, "ui.confirm" or "ui.cancel".
 * @returns What to show, or nothing on touch or when the action has no binding.
 *
 * @example
 * ```tsx
 * import { useInputLabel } from "@cogs/engine";
 *
 * function Start() {
 *     const button = useInputLabel("ui.confirm");
 *     return <Label>{button === undefined ? t("tapToStart") : t("pressToStart", { button })}</Label>;
 * }
 * ```
 */
function useInputLabel(action: string): string | undefined {
    useStore("useInputLabel", labelStore, wholeState);
    return input.label(action);
}

/**
 * {@link input}.selection for a component, eg a controls page, which renders again when the choice
 * or the device used last changes, as either may change what input.bindingLabel says.
 *
 * @returns The player's choice of controls in force.
 *
 * @example
 * ```tsx
 * import { controlsAreCustom, useControlsSelection } from "@cogs/engine";
 *
 * function Changed() {
 *     return <Label>{controlsAreCustom(useControlsSelection(), "keyboard") ? t("custom") : t("standard")}</Label>;
 * }
 * ```
 */
function useControlsSelection(): ControlsSelection {
    useStore("useControlsSelection", labelStore, wholeState);
    return input.selection();
}

/**
 * Sets what to call each time a choice of controls is put in force, until controls are installed again.
 *
 * @param changed - Called after input.apply.
 */
function watchControls(changed: (this: void) => void): void {
    watcher = changed;
}

/** Returns the installed controls; throws when startGame was given none. */
function requireInstalled(): { controls: Controls; selection: ControlsSelection } {
    if (installed === undefined) {
        throw new Error("input: startGame was given no controls");
    }
    return installed;
}

/**
 * Puts a game's controls in force on their default presets, for startGame.
 *
 * @param controls - The game's controls.
 */
function installControls(controls: Controls): void {
    installed = { controls, selection: defaultControls(controls) };
    watcher = undefined;
    input.apply(installed.selection);
}

/**
 * Ends the capture that is waiting, if any, and tells whoever asked for it.
 *
 * @param binding - What was pressed, or nothing when cancelled.
 */
function endCapture(binding: string | undefined): void {
    const done = captureDone;
    if (done === undefined) {
        return;
    }
    captureDone = undefined;
    cogs_native.input_cancel_capture();
    done(binding);
}

export { checkInputLabels, endCapture, input, installControls, useControlsSelection, useInputLabel, watchControls };
export type { InputCaptureDone, InputDevice };
