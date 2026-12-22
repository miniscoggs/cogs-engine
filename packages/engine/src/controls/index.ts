// Controls: a game's actions, contexts and presets, and the player's choice among them.

export {
    controlsAreCustom,
    controlsBindings,
    defaultControls,
    defineControls,
    rebindControls,
    resetControls,
    resolveControls,
} from "./controls";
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
} from "./controls";
