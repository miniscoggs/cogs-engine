#include "replay.h"

#include "cogs/game/native_args.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <lauxlib.h>
#include <lua.h>

#include <cstddef>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace cogs::dev {

namespace {

constexpr std::string_view declared_names[] = {
#include "cogs/dev/declared_natives.inc"
};

using ReplayText = std::shared_ptr<const std::string>; // shared by the runtimes; null for none

class ReplayModule final : public game::RuntimeModule {
  public:
    ReplayModule(ReplayText replay_text, std::map<std::string, std::string> &summary_fields)
        : text(std::move(replay_text)), summary(summary_fields) {}

    std::span<const game::ModuleNative> natives() const override;
    std::span<const std::string_view> declared_natives() const override { return declared_names; }
    void after_script(view::ViewTree &, const assets::Assets &) override {}

    const ReplayText text;
    std::map<std::string, std::string> &summary;
};

ReplayModule &module_of(lua_State *state) {
    return static_cast<ReplayModule &>(game::native_module(state));
}

int dev_replay_text(lua_State *state) {
    const ReplayText &text = module_of(state).text;
    if (text == nullptr) {
        lua_pushnil(state);
    } else {
        lua_pushlstring(state, text->data(), text->size());
    }
    return 1;
}

// dev_replay_finished(matches)
int dev_replay_finished(lua_State *state) {
    luaL_checktype(state, 1, LUA_TBOOLEAN);
    module_of(state).summary["replay"] = lua_toboolean(state, 1) != 0 ? "match" : "differ";
    return 0;
}

constexpr game::ModuleNative native_functions[] = {
    {"dev_replay_text", dev_replay_text},
    {"dev_replay_finished", dev_replay_finished},
};

std::span<const game::ModuleNative> ReplayModule::natives() const { return native_functions; }

ReplayText read_replay(const std::string &path) {
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    if (data == nullptr) {
        SDL_Log("cogs-dev: replay skipped: cannot read '%s': %s", path.c_str(), SDL_GetError());
        return nullptr;
    }
    auto text = std::make_shared<const std::string>(static_cast<const char *>(data), size);
    SDL_free(data);
    SDL_Log("cogs-dev: replaying %s", path.c_str());
    return text;
}

} // namespace

void add_replay(const game::DebugTarget &target) {
    const std::string path = std::exchange(target.replay_path, {});
    const ReplayText text = path.empty() ? nullptr : read_replay(path);
    target.modules.push_back([text, &summary = target.summary] {
        return std::make_unique<ReplayModule>(text, summary);
    });
}

} // namespace cogs::dev
