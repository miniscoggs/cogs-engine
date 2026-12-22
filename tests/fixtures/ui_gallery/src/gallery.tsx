// Every widget on one screen: two columns, or one where the window is narrow.

import { log } from "@cogs/engine";
import type { TextureHandle } from "@cogs/engine";
import { Fragment, h, useState } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";
import { Image } from "@cogs/engine/widgets/image";
import { Label } from "@cogs/engine/widgets/label";
import { Modal } from "@cogs/engine/widgets/modal";
import { Panel } from "@cogs/engine/widgets/panel";

import t from "./strings";

const ICON = 48;
const COLUMN = 468; // dp, of two
const GAP = 12;

/** A panel with a heading. */
function Section(props: { title: string; children?: UiNode }): UiNode {
    return (
        <Panel width="grow">
            <Label variant="heading">{props.title}</Label>
            {props.children}
        </Panel>
    );
}

/** Buttons in each state a still picture can hold. */
function Buttons(props: { onPlay: (this: void) => void }): UiNode {
    return (
        <Section title={t("buttons")}>
            <box direction="row" gap={8}>
                <Button label={t("play")} onPress={props.onPlay} autoFocus />
                <Button label={t("unavailable")} onPress={() => log("gallery: disabled pressed")} disabled />
            </box>
            <Button label={t("wide")} onPress={() => log("gallery: wide pressed")} width="100%" />
        </Section>
    );
}

/** The type scale, alignment and wrapping. */
function Labels(): UiNode {
    return (
        <Section title={t("labels")}>
            <Label>{t("wrapping")}</Label>
            <Label width="100%" textAlign="centre" color="textMuted">{t("centred")}</Label>
            <Label width="100%" textAlign="right" variant="caption">{t("right")}</Label>
        </Section>
    );
}

/** A picture as it is, tinted, faded and stretched. */
function Images(props: { cog: TextureHandle }): UiNode {
    return (
        <Section title={t("images")}>
            <box direction="row" gap={16} alignY="middle">
                <Image texture={props.cog} width={ICON} height={ICON} />
                <Image texture={props.cog} width={ICON} height={ICON} tint="textMuted" />
                <Image texture={props.cog} width={ICON} height={ICON} opacity={0.4} />
                <Image texture={props.cog} width={ICON * 2} height={ICON / 2} />
            </box>
        </Section>
    );
}

/** The whole screen. */
function Gallery(props: { cog: TextureHandle; wide: boolean }): UiNode {
    const [presses, setPresses] = useState(0);
    const [asking, setAsking] = useState(false);
    const openDialog = (): void => {
        log("gallery: dialog opened");
        setAsking(true);
    };
    const closeDialog = (): void => {
        log("gallery: dialog closed");
        setAsking(false);
    };
    const play = (): void => {
        log("gallery: play pressed");
        setPresses((count) => count + 1);
    };
    const columnWidth = props.wide ? COLUMN : "grow";
    return (
        <>
            <box width="100%" height="100%" padding={16} alignX="centre">
                <box width="grow" maxWidth={props.wide ? COLUMN * 2 + GAP : COLUMN} gap={GAP}>
                    <Label variant="title">{t("title")}</Label>
                    <Label variant="caption" color="textMuted">{t("presses", { count: presses })}</Label>
                    <box width="100%" direction={props.wide ? "row" : "column"} gap={GAP}>
                        <box width={columnWidth} gap={GAP}>
                            <Buttons onPlay={play} />
                            <Images cog={props.cog} />
                        </box>
                        <box width={columnWidth} gap={GAP}>
                            <Labels />
                            <Button label={t("openDialog")} onPress={openDialog} />
                        </box>
                    </box>
                </box>
            </box>
            {asking && (
                <Modal title={t("dialogTitle")} onClose={closeDialog}>
                    <Label>{t("dialogBody")}</Label>
                    <box direction="row" gap={8} width="100%" alignX="right">
                        <Button label={t("leave")} onPress={() => log("gallery: leave pressed")} />
                        <Button label={t("stay")} onPress={closeDialog} autoFocus />
                    </box>
                </Modal>
            )}
        </>
    );
}

export default Gallery;
