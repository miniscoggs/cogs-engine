#pragma once

#include "cogs/game/runtime_module.h"

#include <memory>

namespace cogs::ui {

// Layout for a GameRuntime (GameRuntimeOptions::modules): the natives that style nodes, and a
// LayoutPass each frame.
std::unique_ptr<game::RuntimeModule> make_ui_module();

} // namespace cogs::ui
