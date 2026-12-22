import { Fragment, h, useEffect, useRef } from "../ui";
import type { UiNode, UiRef } from "../ui";
import type { ViewNode } from "../view";
import { Label } from "./label";
import { Panel } from "./panel";
import { useTheme } from "./theme";

const MAX_WIDTH = 420; // dp, a comfortable line of body text

/** The props of {@link Modal}. */
interface ModalProps {
    /** Cancelled, or pressed outside: stop rendering it to close it. */
    onClose: (this: void) => void;
    /** A heading above what is inside. */
    title?: string;
    /** In dp; a narrower window makes it narrower. Default 420. */
    maxWidth?: number;
    children?: UiNode;
}

/**
 * Fades an element in when it is mounted.
 *
 * @param seconds - How long it takes.
 * @returns The ref for the element.
 */
function useFadeIn(seconds: number): UiRef<ViewNode | undefined> {
    const node = useRef<ViewNode>();
    useEffect(() => {
        if (node.current !== undefined) {
            node.current.opacity = 0;
            node.current.tween({ opacity: 1 }, { duration: seconds });
        }
    }, []);
    return node;
}

/**
 * A dialog in the middle of the window, over a backdrop that dims the rest. While it is mounted,
 * pointers and focus reach only what is inside it.
 *
 * Render it at the top of what is mounted and last, not inside a `<box>` or a panel, which would
 * lay it out as one of its own children.
 *
 * @param props - What is inside and what closing it does.
 *
 * @example
 * ```tsx
 * import { Fragment, h, useState } from "@cogs/engine/ui";
 * import { Button } from "@cogs/engine/widgets/button";
 * import { Modal } from "@cogs/engine/widgets/modal";
 *
 * function Menu() {
 *     const [asking, setAsking] = useState(false);
 *     return (
 *         <>
 *             <Button label="Quit" onPress={() => setAsking(true)} />
 *             {asking && (
 *                 <Modal title="Quit?" onClose={() => setAsking(false)}>
 *                     <Button label="Stay" onPress={() => setAsking(false)} autoFocus />
 *                 </Modal>
 *             )}
 *         </>
 *     );
 * }
 * ```
 */
function Modal(props: ModalProps): UiNode {
    const { onClose, title, maxWidth = MAX_WIDTH } = props;
    const { colors, motion, spacing } = useTheme();
    const backdrop = useFadeIn(motion.normal);
    const front = useFadeIn(motion.normal);
    const close = (): boolean => {
        onClose();
        return true;
    };
    return (
        <>
            <box ref={backdrop} edgeToEdge width="100%" height="100%" fill={colors.scrim} />
            <box ref={front} width="100%" height="100%" padding={spacing.large} alignX="centre" alignY="middle">
                <Panel scope width="grow" maxWidth={maxWidth} padding="large" gap="medium" onCancel={close} onOutside={close}>
                    {title !== undefined && <Label variant="heading">{title}</Label>}
                    {props.children}
                </Panel>
            </box>
        </>
    );
}

export { Modal };
export type { ModalProps };
