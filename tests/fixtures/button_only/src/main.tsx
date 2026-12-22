// Uses one widget, for the test that a bundle holds only the widgets it imports.

import { h } from "@cogs/engine/ui";
import type { UiNode } from "@cogs/engine/ui";
import { Button } from "@cogs/engine/widgets/button";

/** Returns a button that does nothing. */
function onlyButton(): UiNode {
    return <Button label="Play" onPress={() => undefined} />;
}

export { onlyButton };
