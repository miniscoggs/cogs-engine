#include "crash_module.h"

#include "cogs/game/native_args.h"

#include <lauxlib.h>
#include <lua.h>

#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace crash_app {

namespace {

constexpr std::string_view declared[] = {
#include "cogs/crash/declared_natives.inc"
};

int *volatile nowhere = nullptr; // volatile, so that the compiler cannot tell

class CrashModule final : public cogs::game::RuntimeModule {
  public:
    std::span<const cogs::game::ModuleNative> natives() const override { return table; }
    std::span<const std::string_view> declared_natives() const override { return declared; }

    void after_script(cogs::view::ViewTree & /*tree*/,
                      const cogs::assets::Assets & /*assets*/) override {
        if (throws_) {
            throw std::runtime_error("thrown on purpose");
        }
    }

  private:
    // crash_on_purpose(kind)
    static int crash_on_purpose(lua_State *state) {
        const std::string_view kind = luaL_checkstring(state, 1);
        if (kind == "memory") {
            *nowhere = 1;
        } else if (kind == "abort") {
            std::abort();
        }
        // thrown after the script's call, which would catch it
        static_cast<CrashModule &>(cogs::game::native_module(state)).throws_ = true;
        return 0;
    }

    static constexpr cogs::game::ModuleNative table[] = {{"crash_on_purpose", crash_on_purpose}};

    bool throws_ = false;
};

} // namespace

std::unique_ptr<cogs::game::RuntimeModule> make_crash_module() {
    return std::make_unique<CrashModule>();
}

} // namespace crash_app
