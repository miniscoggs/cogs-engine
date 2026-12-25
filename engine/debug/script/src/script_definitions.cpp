#include "script_definitions.h"

#include "cogs/script/script_access.h"

#include <lua.h>

#include <algorithm>
#include <iterator>
#include <optional>

namespace cogs::debug {

namespace {

constexpr std::string_view declared_names[] = {
#include "cogs/debug/declared_natives.inc"
};

std::vector<std::string_view> declared(bool commands) {
    std::vector<std::string_view> names;
    std::copy_if(std::begin(declared_names), std::end(declared_names), std::back_inserter(names),
                 [commands](std::string_view name) {
                     return (name.substr(0, 6) == "debug_") == commands;
                 });
    return names;
}

} // namespace

std::span<const std::string_view> declared_command_natives() {
    static const std::vector<std::string_view> names = declared(true);
    return names;
}

std::span<const std::string_view> declared_display_natives() {
    static const std::vector<std::string_view> names = declared(false);
    return names;
}

bool call_script(game::GameRuntime &runtime, const ConsolePrinter &print, const std::string &name,
                 std::string_view kind, int (*function)(lua_State *), void *data) {
    if (runtime.failed()) {
        print(name + " failed: the script has stopped");
        return false;
    }
    lua_State *state = script::ScriptHostAccess::state(runtime.script());
    lua_pushcfunction(state, function);
    lua_pushlightuserdata(state, data);
    const std::optional<script::ScriptError> error = script::ScriptHostAccess::call(
        runtime.script(), std::string(kind) + " " + name, 1);
    if (error) {
        runtime.excuse_error();
        print(name + " failed: " + error->message.substr(0, error->message.find('\n')));
    }
    return !error;
}

} // namespace cogs::debug
