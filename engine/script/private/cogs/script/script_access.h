#pragma once

// Private to engine/script and engine/game (and their tests): the Lua state behind a host, for
// binding native functions with sol2.

#include "cogs/script/script_host.h"

struct lua_State;

namespace cogs::script {

struct ScriptHostAccess {
    static lua_State *state(ScriptHost &host);
};

} // namespace cogs::script
