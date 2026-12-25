#pragma once

#include "cogs/debug/debug_host.h"
#include "cogs/game/game_runtime.h"
#include "cogs/game/runtime_module.h"

#include <memory>

namespace cogs::debug {

// Registers the displays a script defines (packages/engine/src/debug/displays.ts) as windows of a
// DebugHost while the runtime that defined them is the one running. Each frame one is shown makes
// one protected call into the script, whose ImGui calls (imgui.ts) fill the window; one that
// throws is logged and counted as every script error is and hidden, and the game carries on.
class ScriptDisplays {
  public:
    // Both must outlive this and every module made. `runtime` is the app's own pointer, which a hot
    // reload replaces.
    ScriptDisplays(DebugHost &host, const std::unique_ptr<game::GameRuntime> &runtime);

    // The module with the script's side of this, for GameRuntimeOptions::modules.
    game::RuntimeModuleFactory module_factory() const;
    // Registers the displays of the runtime that loaded last, showing those that share a name with
    // one shown until now; call it once `runtime` is that one.
    void adopt();

    struct Shared; // private to script_displays.cpp

  private:
    std::shared_ptr<Shared> shared_; // with the modules
};

} // namespace cogs::debug
