#pragma once

#include "cogs/assets/assets.h"
#include "cogs/view/view_tree.h"

#include <functional>
#include <memory>
#include <span>
#include <string_view>

struct lua_State;

namespace cogs::game {

// A function of the cogs_native table; engine/game's native_args.h reads its arguments.
struct ModuleNative {
    const char *name;
    int (*function)(lua_State *);
};

// An optional part of a GameRuntime, which a game's executable links only when it asks for it (see
// cogs_add_scripted_app's MODULES).
class RuntimeModule {
  public:
    virtual ~RuntimeModule() = default;

    // What it adds to cogs_native, and the names its own typings declare, which must agree.
    virtual std::span<const ModuleNative> natives() const = 0;
    virtual std::span<const std::string_view> declared_natives() const = 0;

    // Called every frame after the script's frame function, before anything draws the tree.
    virtual void after_script(view::ViewTree &tree, const assets::Assets &assets) = 0;
};

using RuntimeModuleFactory = std::function<std::unique_ptr<RuntimeModule>()>;

} // namespace cogs::game
