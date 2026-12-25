// Cog Catcher's bundle for `cogs_headless replay` with its debug actions, which a devOnly report needs.

import { installDebugActions } from "@cogs/engine/debug/actions";
import "@cogs/engine/debug/tools/set_value";

import { cogCatcherGame } from "../rules/cog_catcher";
import "./actions";

installDebugActions(cogCatcherGame);

export { runReplay } from "../headless";
