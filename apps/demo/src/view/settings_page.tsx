// The settings page: volume, UI scale, fullscreen where there is one, and the way to the controls.

import { platform } from "@cogs/engine";
import type { TextureHandle, ViewMetrics } from "@cogs/engine";
import { h, useState } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";
import { Label } from "@cogs/engine/widgets/label";
import { Slider } from "@cogs/engine/widgets/slider";
import { useTheme } from "@cogs/engine/widgets/theme";
import { Toggle } from "@cogs/engine/widgets/toggle";

import { screens, settings } from "../control";
import { MenuPanel, Screen } from "./screen";
import t from "./strings";
import { sizes, WIDE } from "./theme";

/** The props of the settings and controls pages. */
interface PageProps {
    /** Absent over a paused game. */
    background?: TextureHandle;
    metrics: ViewMetrics;
}

/** A setting from 0 to 1.5, picked in percent. */
interface PercentProps {
    name: string;
    wide: boolean;
    /** In percent, as are the rest. */
    value: number;
    min: number;
    max: number;
    step: number;
    onChange: (this: void, value: number) => void;
    onCommit?: (this: void, value: number) => void;
    autoFocus?: boolean;
}

/** Goes back a screen. */
function back(): boolean {
    screens.dispatch({ type: "back" });
    return true;
}

/** A slider between its name and its value, or under them where the window is narrow. */
function Percent(props: PercentProps): UiNode {
    const { name, wide, ...slider } = props;
    const { spacing } = useTheme();
    const inset = { left: spacing.small, right: spacing.small }; // in line with the toggle's text
    const value = <Label width={sizes.percent} textAlign="right">{t("percent", { value: slider.value })}</Label>;
    if (wide) {
        return (
            <box width="100%" direction="row" gap={spacing.small} padding={inset} alignY="middle">
                <Label width={sizes.settingName}>{name}</Label>
                <Slider {...slider} />
                {value}
            </box>
        );
    }
    return (
        <box width="100%">
            <box width="100%" direction="row" padding={inset}>
                <Label width="grow">{name}</Label>
                {value}
            </box>
            <Slider {...slider} />
        </box>
    );
}

/** The UI scale, put in force only when let go, so the slider does not move under the pointer. */
function UiScale(props: { wide: boolean }): UiNode {
    const [shown, setShown] = useState(() => Math.round(settings.get("ui.scale") * 100));
    return (
        <Percent
            name={t("uiScale")}
            wide={props.wide}
            value={shown}
            min={75}
            max={150}
            step={25}
            onChange={setShown}
            onCommit={(percent) => settings.set("ui.scale", percent / 100)}
        />
    );
}

function SettingsPage(props: PageProps): UiNode {
    const wide = props.metrics.width >= WIDE;
    const volume = settings.useSetting("audio.masterVolume");
    const fullscreen = settings.useSetting("display.fullscreen");
    return (
        <Screen background={props.background} onCancel={back}>
            <MenuPanel title={t("settings")}>
                <Percent
                    name={t("volume")}
                    wide={wide}
                    value={Math.round(volume * 100)}
                    min={0}
                    max={100}
                    step={10}
                    onChange={(percent) => settings.set("audio.masterVolume", percent / 100)}
                    autoFocus
                />
                <UiScale wide={wide} />
                {platform.supports("fullscreen") && (
                    <Toggle label={t("fullscreen")} value={fullscreen} onChange={(on) => settings.set("display.fullscreen", on)} />
                )}
                <Button label={t("controls")} width="100%" onPress={() => screens.dispatch({ type: "openControls" })} />
                <Button label={t("back")} width="100%" onPress={back} />
            </MenuPanel>
        </Screen>
    );
}

export { back, SettingsPage as default };
export type { PageProps };
