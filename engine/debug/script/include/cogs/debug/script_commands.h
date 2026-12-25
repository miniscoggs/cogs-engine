#pragma once

#include "cogs/debug/commands.h"
#include "cogs/game/game_runtime.h"
#include "cogs/game/runtime_module.h"

#include <memory>

namespace cogs::debug {

// Puts the commands a script defines (packages/engine/src/debug/commands.ts) in a CommandRegistry
// while the runtime that defined them is the one running. Running one, checking a choice and
// completing one each make a protected call into the script; one that throws is logged and counted
// as every script error is and prints a line, and the game carries on. A Dev command is left out,
// with a line in the log, unless the registry allows them.
class ScriptCommands {
  public:
    // Both must outlive this and every module made. `runtime` is the app's own pointer, which a hot
    // reload replaces.
    ScriptCommands(CommandRegistry &commands, const std::unique_ptr<game::GameRuntime> &runtime);

    // The module with the script's side of this, for GameRuntimeOptions::modules.
    game::RuntimeModuleFactory module_factory() const;
    // Adds the commands of the runtime that loaded last; call it once `runtime` is that one.
    void adopt();

    struct Shared; // private to script_commands.cpp

  private:
    std::shared_ptr<Shared> shared_; // with the modules
};

} // namespace cogs::debug
