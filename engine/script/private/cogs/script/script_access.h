#pragma once

// Private to engine/script, engine/game, the script bridge and the headless runner: the Lua state behind a host, for
// binding native functions with sol2.

#include "cogs/script/script_host.h"

struct lua_State;

namespace cogs::script {

struct ScriptHostAccess {
    static lua_State *state(ScriptHost &host);

    // Calls the function below `argument_count` arguments on the stack top, protected, discarding
    // its results; both are popped. A failure is logged with its TypeScript traceback, counted
    // and returned, as for ScriptHost::call.
    static std::optional<ScriptError> call(ScriptHost &host, std::string_view label,
                                           int argument_count);
};

} // namespace cogs::script
