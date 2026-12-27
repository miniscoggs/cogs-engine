#pragma once

#include "cogs/game/runtime_module.h"

#include <memory>

namespace crash_app {

// Adds cogs_native.crash_on_purpose, which ends the process.
std::unique_ptr<cogs::game::RuntimeModule> make_crash_module();

} // namespace crash_app
