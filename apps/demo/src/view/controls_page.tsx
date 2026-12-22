// The controls page: a preset per device, and a key and a controller button per action, each
// changed by pressing the new one.

import { controlsAreCustom, input, useControlsSelection } from "@cogs/engine";
import type { ControlsDevice, ViewMetrics } from "@cogs/engine";
import { Fragment, h, useEffect, useState } from "@cogs/engine/ui";
import type { UiBoxProps, UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";
import { Label } from "@cogs/engine/widgets/label";
import { Modal } from "@cogs/engine/widgets/modal";
import { Panel } from "@cogs/engine/widgets/panel";
import { useTheme } from "@cogs/engine/widgets/theme";

import { actionLabels, CANCEL_BINDINGS, captureBinding, resetDevice, stepPreset } from "../control";
import type { DemoAction } from "../control";
import { Screen } from "./screen";
import { back } from "./settings_page";
import type { PageProps } from "./settings_page";
import t from "./strings";
import { sizes, WIDE } from "./theme";

const DEVICES: readonly { device: ControlsDevice; name: string }[] = [
    { device: "keyboard", name: t("keyboard") },
    { device: "controller", name: t("controller") },
];

const ACTIONS: readonly { action: DemoAction; name: string }[] = [
    { action: "left", name: t("moveLeft") },
    { action: "right", name: t("moveRight") },
    { action: "pause", name: t("pause") },
];

const PRESET_NAMES: Readonly<Record<string, string>> = {
    arrows: t("presetArrows"),
    wasd: t("presetWasd"),
    stick: t("presetStick"),
    shoulders: t("presetShoulders"),
};

const COLUMN = "50%"; // not "grow", which gives a longer label more

/** Heights in dp the page needs, wide and narrow; in less it starts at the top, so Back shows. */
const FULL_HEIGHT = { wide: 420, narrow: 640 };

/** A binding being waited for. */
interface Capture {
    device: ControlsDevice;
    action: DemoAction;
}

/** The device's preset between the buttons that change it. */
function PresetPicker(props: { device: ControlsDevice; width: UiBoxProps["width"] }): UiNode {
    const { device } = props;
    const selection = useControlsSelection();
    const { spacing } = useTheme();
    const name = controlsAreCustom(selection, device) ? t("custom") : PRESET_NAMES[selection[device].preset];
    return (
        <box width={props.width} direction="row" gap={spacing.small} alignY="middle">
            <Button label={t("previous")} onPress={() => stepPreset(device, -1)} />
            <Label width="grow" textAlign="centre">{name}</Label>
            <Button label={t("next")} onPress={() => stepPreset(device, 1)} />
        </box>
    );
}

/** A row of the page: a name, if any, then one thing per device, in equal columns. */
function Row(props: { name?: string; wide: boolean; children?: UiNode }): UiNode {
    const { spacing } = useTheme();
    const columns = (
        <box width={props.wide ? "grow" : "100%"} direction="row" gap={spacing.small} alignY="middle">
            {props.children}
        </box>
    );
    if (props.wide) {
        return (
            <box width="100%" direction="row" gap={spacing.small} alignY="middle">
                <Label width={sizes.actionName}>{props.name ?? ""}</Label>
                {columns}
            </box>
        );
    }
    return (
        <box width="100%">
            {props.name !== undefined && <Label variant="caption" color="textMuted">{props.name}</Label>}
            {columns}
        </box>
    );
}

/** The preset pickers and the devices' names, in the columns or, where narrow, above them. */
function Presets(props: { wide: boolean }): UiNode {
    if (props.wide) {
        return (
            <>
                <Row wide>
                    {DEVICES.map(({ device, name }) => (
                        <Label key={device} width={COLUMN} textAlign="centre" color="textMuted">{name}</Label>
                    ))}
                </Row>
                <Row wide name={t("preset")}>
                    {DEVICES.map(({ device }) => <PresetPicker key={device} device={device} width={COLUMN} />)}
                </Row>
            </>
        );
    }
    return (
        <>
            {DEVICES.map(({ device, name }) => (
                <box key={device} width="100%">
                    <Label variant="caption" color="textMuted">{name}</Label>
                    <PresetPicker device={device} width="100%" />
                </box>
            ))}
        </>
    );
}

/** What to press, and how not to, while a binding is waited for. */
function CaptureModal(props: { capture: Capture }): UiNode {
    const { device, action } = props.capture;
    const name = ACTIONS.find((candidate) => candidate.action === action)?.name ?? "";
    const cancel = (): void => input.cancelCapture();
    return (
        <Modal title={device === "keyboard" ? t("pressKey", { action: name }) : t("pressButton", { action: name })} onClose={cancel}>
            <Label color="textMuted">{t("cancelCapture", { button: input.bindingLabel(CANCEL_BINDINGS[device]) })}</Label>
            <Button label={t("cancel")} width="100%" onPress={cancel} />
        </Modal>
    );
}

/**
 * Returns whether the window is too low for the whole page.
 *
 * @param metrics - The window.
 * @param wide - Whether the page is laid out wide.
 */
function tooLow(metrics: ViewMetrics, wide: boolean): boolean {
    return metrics.height - metrics.safeTop - metrics.safeBottom < (wide ? FULL_HEIGHT.wide : FULL_HEIGHT.narrow);
}

function ControlsPage(props: PageProps): UiNode {
    const { metrics } = props;
    const wide = metrics.width >= WIDE;
    const { spacing } = useTheme();
    const selection = useControlsSelection();
    const [capture, setCapture] = useState<Capture | undefined>(undefined);
    useEffect(() => () => input.cancelCapture(), []);
    const rebind = (device: ControlsDevice, action: DemoAction): void => {
        captureBinding(device, action, () => setCapture(undefined));
        setCapture({ device, action });
    };
    return (
        <>
            <Screen background={props.background} top={tooLow(metrics, wide)} onCancel={back}>
                <Panel width="grow" maxWidth={wide ? sizes.controls : sizes.menu} padding="large">
                    <box width="100%" direction="row" gap={spacing.small} alignY="middle">
                        <Label variant={wide ? "title" : "heading"} width="grow">{t("controls")}</Label>
                        <Button label={t("back")} onPress={back} />
                    </box>
                    <Presets wide={wide} />
                    {ACTIONS.map(({ action, name }) => (
                        <Row key={action} wide={wide} name={name}>
                            {DEVICES.map(({ device }) => {
                                const labels = actionLabels(selection, device, action);
                                return (
                                    <Button
                                        key={device}
                                        label={labels.length > 0 ? labels.join(" / ") : t("unbound")}
                                        width={COLUMN}
                                        onPress={() => rebind(device, action)}
                                        autoFocus={action === "left" && device === "keyboard"}
                                    />
                                );
                            })}
                        </Row>
                    ))}
                    <Row wide={wide}>
                        {DEVICES.map(({ device, name }) => (
                            <Button key={device} label={t("reset", { device: name })} width={COLUMN} onPress={() => resetDevice(device)} />
                        ))}
                    </Row>
                </Panel>
            </Screen>
            {capture !== undefined && <CaptureModal capture={capture} />}
        </>
    );
}

export default ControlsPage;
