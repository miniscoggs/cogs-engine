#include "cogs/debug/tools.h"

#include "cogs/debug/debug_host.h"
#include "cogs/game/runtime_module.h"
#include "time_tools.h"

#include <SDL3/SDL_log.h>

#include <lua.h>

#include <memory>
#include <span>
#include <string_view>

namespace cogs::debug {

namespace {

constexpr std::string_view declared_names[] = {
#include "cogs/debug_tools/declared_natives.inc"
};

int tools_linked(lua_State *state) {
    lua_pushboolean(state, 1);
    return 1;
}

constexpr game::ModuleNative native_functions[] = {{"tools_linked", tools_linked}};

// Tells scripts that the library is here, as those that change the game need it to be.
class ToolsModule final : public game::RuntimeModule {
  public:
    std::span<const game::ModuleNative> natives() const override { return native_functions; }
    std::span<const std::string_view> declared_natives() const override { return declared_names; }
    void after_script(view::ViewTree &, const assets::Assets &) override {}
};

} // namespace

void register_tools(const game::DebugTarget &target) {
    SDL_Log("cogs-debug: tools");
    target.host.commands().allow_dev_tier();
    target.modules.push_back([] { return std::make_unique<ToolsModule>(); });
    add_time_tools(target);
}

} // namespace cogs::debug
