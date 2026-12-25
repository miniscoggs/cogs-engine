#pragma once

// Private to the script bridge: what the runtime modules of its commands and displays share.

#include "cogs/game/game_runtime.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct lua_State;

namespace cogs::debug {

using ConsolePrinter = std::function<void(std::string_view)>;

// The names packages/engine/src/debug/native.d.ts declares: those of the commands' natives, which
// begin with debug_, or all the others, the displays'.
std::span<const std::string_view> declared_command_natives();
std::span<const std::string_view> declared_display_natives();

// Runs `function` protected with `data` as its one argument. False when it threw or the script has
// stopped, having said so in the console; an error is logged and counted, and the game carries on.
bool call_script(game::GameRuntime &runtime, const ConsolePrinter &print, const std::string &name,
                 std::string_view kind, int (*function)(lua_State *), void *data);

template <typename Definition> class ScriptDefinitions;

// Where the definitions of whichever runtime is running go.
template <typename Definition> struct DefinitionTarget {
    // the app's own pointer, which a hot reload replaces
    const std::unique_ptr<game::GameRuntime> &runtime;
    std::function<bool(const std::string &)> taken;
    std::function<void(Definition)> add;
    std::function<void(const std::string &)> remove;
    ScriptDefinitions<Definition> *latest = nullptr; // of the runtime made last, perhaps loading
    ScriptDefinitions<Definition> *active = nullptr; // those added

    // Swaps in the latest runtime's definitions; call it once `runtime` is that one.
    void adopt() {
        if (latest == nullptr || latest == active) {
            return;
        }
        if (active != nullptr) {
            active->withdraw();
        }
        latest->activate();
    }
};

// What one runtime's script has defined, by unique name. It waits until the runtime is the running
// one, as a hot reload loads the new script beside the old one and may fail.
template <typename Definition> class ScriptDefinitions {
  public:
    explicit ScriptDefinitions(DefinitionTarget<Definition> &target) : target_(target) {
        target_.latest = this;
    }
    ~ScriptDefinitions() {
        withdraw();
        if (target_.latest == this) {
            target_.latest = nullptr;
        }
    }
    ScriptDefinitions(const ScriptDefinitions &) = delete;
    ScriptDefinitions &operator=(const ScriptDefinitions &) = delete;

    bool taken(const std::string &name) const {
        // the running script's are replaced by those of the one a hot reload is loading
        const bool replaced =
            target_.active != nullptr && target_.active != this && target_.active->has(name);
        return has(name) || (!replaced && target_.taken(name));
    }

    void define(Definition definition) {
        names_.push_back(definition.name);
        if (target_.active == this) {
            target_.add(std::move(definition));
        } else {
            waiting_.push_back(std::move(definition));
        }
    }

    void activate() {
        target_.active = this;
        for (Definition &definition : waiting_) {
            target_.add(std::move(definition));
        }
        waiting_.clear();
    }

    void withdraw() {
        if (target_.active != this) {
            return;
        }
        for (const std::string &name : names_) {
            target_.remove(name);
        }
        target_.active = nullptr;
    }

  private:
    bool has(const std::string &name) const {
        return std::find(names_.begin(), names_.end(), name) != names_.end();
    }

    DefinitionTarget<Definition> &target_;
    std::vector<std::string> names_; // of all it defined
    std::vector<Definition> waiting_;
};

} // namespace cogs::debug
