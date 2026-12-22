// What the Controls page does to the player's choice of controls. Each change is in force at once,
// and the settings save it.

import { controlsBindings, input, rebindControls, resetControls } from "@cogs/engine";
import type { ControlsDevice, ControlsSelection } from "@cogs/engine";

import controls from "./controls";
import type { DemoAction } from "./controls";

/** What gives up a capture on each device, so neither can be bound by one. */
const CANCEL_BINDINGS: Readonly<Record<ControlsDevice, string>> = { keyboard: "Escape", controller: "pad:east" };

/**
 * Returns what to show for each of an action's bindings on a device, the one a rebind replaces first.
 *
 * @param selection - The player's choice.
 * @param device - The device.
 * @param action - The action.
 */
function actionLabels(selection: ControlsSelection, device: ControlsDevice, action: DemoAction): string[] {
    return controlsBindings(controls, selection, device, action).map((binding) => input.bindingLabel(binding));
}

/**
 * Binds an action to the next press on a device; the device's cancel press leaves it as it was.
 *
 * @param device - The device.
 * @param action - The action.
 * @param done - Called once the wait is over, whichever way.
 */
function captureBinding(device: ControlsDevice, action: DemoAction, done: (this: void) => void): void {
    input.capture(device, (binding) => {
        done();
        if (binding !== undefined && binding !== CANCEL_BINDINGS[device]) {
            input.apply(rebindControls(controls, input.selection(), device, action, binding));
        }
    });
}

/**
 * Puts a device on the preset before or after its own, round the ends, dropping any changes.
 *
 * @param device - The device.
 * @param step - -1 or 1.
 */
function stepPreset(device: ControlsDevice, step: -1 | 1): void {
    const selection = input.selection();
    const presets = controls.presets[device];
    const current = presets.findIndex((preset) => preset.id === selection[device].preset);
    const next = presets[(current + step + presets.length) % presets.length];
    if (next !== undefined) {
        input.apply({ ...selection, [device]: { preset: next.id, overrides: {} } });
    }
}

/**
 * Puts a device back to its default preset.
 *
 * @param device - The device.
 */
function resetDevice(device: ControlsDevice): void {
    input.apply(resetControls(controls, input.selection(), device));
}

export { actionLabels, CANCEL_BINDINGS, captureBinding, resetDevice, stepPreset };
