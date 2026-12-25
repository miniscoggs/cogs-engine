#include "cogs/debug/script_commands.h"

#include "cogs/game/native_args.h"
#include "cogs/input/binding_names.h"
#include "cogs/script/script_access.h"

#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace cogs::debug {

namespace {

class ScriptModule;

using Values = std::vector<CommandValue>;

constexpr std::string_view declared_native_names[] = {
#include "cogs/debug/declared_natives.inc"
};

constexpr game::OptionNames<Tier, 2> tier_names = {{
    {"display", Tier::Display},
    {"dev", Tier::Dev},
}};

constexpr game::OptionNames<ArgumentType, 7> argument_type_names = {{
    {"int", ArgumentType::Int},
    {"number", ArgumentType::Number},
    {"bool", ArgumentType::Bool},
    {"text", ArgumentType::Text},
    {"choice", ArgumentType::Choice},
    {"key", ArgumentType::Key},
    {"rest", ArgumentType::Rest},
}};

} // namespace

struct ScriptCommands::Shared {
    CommandRegistry &commands;
    const std::unique_ptr<game::GameRuntime> &runtime;
    ScriptModule *latest = nullptr; // of the runtime made last, which may still be loading
    ScriptModule *active = nullptr; // whose commands are in the registry
};

namespace {

// A call of the script's entry function, made by call_entry.
struct EntryCall {
    int entry_ref = LUA_NOREF;
    const std::string &command;
    const std::vector<CommandArgument> &arguments;
    const Values *values = nullptr;   // to run the command with, or
    std::size_t completing = 0;       // the argument to complete
    std::string_view typed;           // and what is typed of it
    std::vector<std::string> choices; // the answer
};

void push_text(lua_State *state, std::string_view text) {
    lua_pushlstring(state, text.data(), text.size());
}

void push_value(lua_State *state, const CommandArgument &argument, const CommandValue &value) {
    if (const auto *integer = std::get_if<std::int64_t>(&value)) {
        if (argument.type == ArgumentType::Key) { // scripts name keys as bindings do
            push_text(state, input::binding_text({input::InputSource::Key,
                                                  static_cast<std::uint32_t>(*integer)}));
        } else {
            lua_pushinteger(state, *integer);
        }
    } else if (const auto *number = std::get_if<double>(&value)) {
        lua_pushnumber(state, *number);
    } else if (const auto *flag = std::get_if<bool>(&value)) {
        lua_pushboolean(state, *flag ? 1 : 0);
    } else {
        push_text(state, std::get<std::string>(value));
    }
}

// The list of texts on the stack top.
void read_choices(lua_State *state, EntryCall &call) {
    if (!lua_istable(state, -1)) {
        luaL_error(state, "the choices of <%s> are a %s, not a list",
                   call.arguments[call.completing].name.c_str(), luaL_typename(state, -1));
    }
    const lua_Integer count = luaL_len(state, -1);
    for (lua_Integer index = 1; index <= count; ++index) {
        if (lua_geti(state, -1, index) != LUA_TSTRING) {
            luaL_error(state, "a choice of <%s> is a %s, not text",
                       call.arguments[call.completing].name.c_str(), luaL_typename(state, -1));
        }
        call.choices.emplace_back(lua_tostring(state, -1));
        lua_pop(state, 1);
    }
}

// Run protected: the script's entry function with an EntryCall.
int call_entry(lua_State *state) {
    auto &call = *static_cast<EntryCall *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, call.entry_ref);
    lua_pushstring(state, call.values != nullptr ? "run" : "complete");
    push_text(state, call.command);
    if (call.values == nullptr) {
        lua_pushinteger(state, static_cast<lua_Integer>(call.completing));
        push_text(state, call.typed);
        lua_call(state, 4, 1);
        read_choices(state, call);
        return 0;
    }
    const auto count = static_cast<int>(call.values->size());
    luaL_checkstack(state, count, "too many arguments");
    for (std::size_t index = 0; index < call.values->size(); ++index) {
        push_value(state, call.arguments[index], (*call.values)[index]);
    }
    lua_call(state, 2 + count, 0);
    return 0;
}

// One runtime's half: the natives, the script's entry function and the commands it defined.
class ScriptModule final : public game::RuntimeModule {
  public:
    explicit ScriptModule(std::shared_ptr<ScriptCommands::Shared> shared)
        : shared_(std::move(shared)) {
        shared_->latest = this;
    }
    ~ScriptModule() override {
        withdraw();
        if (shared_->latest == this) {
            shared_->latest = nullptr;
        }
    }

    std::span<const game::ModuleNative> natives() const override;
    std::span<const std::string_view> declared_natives() const override {
        return declared_native_names;
    }
    void after_script(view::ViewTree &, const assets::Assets &) override {}

    int entry_ref = LUA_NOREF;

    void print(std::string_view text) { shared_->commands.print(text); }

    // What stops a command being defined; empty when nothing does.
    std::string refusal(const Command &command) const {
        // the running script's are replaced by those of the one a hot reload is loading
        const bool replaced = shared_->active != nullptr && shared_->active != this &&
                              shared_->active->has(command.name);
        if (has(command.name) || (!replaced && shared_->commands.find(command.name) != nullptr)) {
            return "there is already one of that name";
        }
        return definition_error(command);
    }

    void define(Command command) {
        names_.push_back(command.name);
        if (shared_->active == this) {
            shared_->commands.add(std::move(command));
        } else {
            waiting_.push_back(std::move(command));
        }
    }

    void activate() {
        shared_->active = this;
        for (Command &command : waiting_) {
            shared_->commands.add(std::move(command));
        }
        waiting_.clear();
    }

    void withdraw() {
        if (shared_->active != this) {
            return;
        }
        for (const std::string &name : names_) {
            shared_->commands.remove(name);
        }
        shared_->active = nullptr;
    }

    void run(const std::string &command, const Values &values) {
        EntryCall call{entry_ref, command, arguments_of(command), &values, 0, {}, {}};
        enter(call);
    }

    std::vector<std::string> choices(const std::string &command, std::size_t argument,
                                     std::string_view typed) {
        EntryCall call{entry_ref, command, arguments_of(command), nullptr, argument, typed, {}};
        return enter(call) ? std::move(call.choices) : std::vector<std::string>();
    }

  private:
    bool has(const std::string &name) const {
        return std::find(names_.begin(), names_.end(), name) != names_.end();
    }

    const std::vector<CommandArgument> &arguments_of(const std::string &command) const {
        return shared_->commands.find(command)->arguments;
    }

    // Calls the script; false, having said so in the console, when it threw.
    bool enter(EntryCall &call) {
        game::GameRuntime &runtime = *shared_->runtime;
        if (runtime.failed()) {
            print(call.command + " failed: the script has stopped");
            return false;
        }
        lua_State *state = script::ScriptHostAccess::state(runtime.script());
        lua_pushcfunction(state, call_entry);
        lua_pushlightuserdata(state, &call);
        const std::optional<script::ScriptError> error = script::ScriptHostAccess::call(
            runtime.script(), "command " + call.command, 1);
        if (error) {
            runtime.excuse_error();
            print(call.command + " failed: " + error->message.substr(0, error->message.find('\n')));
        }
        return !error;
    }

    std::shared_ptr<ScriptCommands::Shared> shared_;
    std::vector<std::string> names_; // of every command it defined
    std::vector<Command> waiting_;   // those defined before its runtime was the running one
};

ScriptModule &module_of(lua_State *state) {
    return static_cast<ScriptModule &>(game::native_module(state));
}

// The text in a field of the table on the stack top.
std::string text_field(lua_State *state, const char *field) {
    if (lua_getfield(state, -1, field) != LUA_TSTRING) {
        luaL_error(state, "cogs_native.debug_define_command: an argument's %s must be text", field);
    }
    std::string text = lua_tostring(state, -1);
    lua_pop(state, 1);
    return text;
}

// debug_connect(entry): the one function the engine calls to run and complete the script's commands
int debug_connect(lua_State *state) {
    luaL_checktype(state, 1, LUA_TFUNCTION);
    ScriptModule &module = module_of(state);
    lua_settop(state, 1);
    luaL_unref(state, LUA_REGISTRYINDEX, module.entry_ref);
    module.entry_ref = luaL_ref(state, LUA_REGISTRYINDEX);
    return 0;
}

// debug_define_command(name, help, tier, arguments)
int debug_define_command(lua_State *state) {
    ScriptModule &module = module_of(state);
    if (module.entry_ref == LUA_NOREF) {
        return luaL_error(state, "cogs_native.debug_define_command: call debug_connect first");
    }
    Command command;
    command.name = luaL_checkstring(state, 1);
    command.help = luaL_checkstring(state, 2);
    const std::optional<Tier> tier = game::find_option(luaL_checkstring(state, 3), tier_names);
    luaL_argcheck(state, tier.has_value(), 3, "must be display or dev");
    command.tier = *tier;
    luaL_checktype(state, 4, LUA_TTABLE);
    lua_settop(state, 4);
    const lua_Integer count = luaL_len(state, 4);
    for (lua_Integer position = 1; position <= count; ++position) {
        lua_geti(state, 4, position);
        luaL_checktype(state, -1, LUA_TTABLE);
        CommandArgument argument;
        argument.name = text_field(state, "name");
        const std::string type_name = text_field(state, "type");
        const std::optional<ArgumentType> type = game::find_option(type_name, argument_type_names);
        if (!type) {
            return luaL_error(state, "cogs_native.debug_define_command: there is no type '%s'",
                              type_name.c_str());
        }
        argument.type = *type;
        lua_getfield(state, -1, "optional");
        argument.optional = lua_toboolean(state, -1) != 0;
        lua_pop(state, 2);
        if (argument.type == ArgumentType::Choice) {
            argument.choices = [&module, name = command.name,
                                index = command.arguments.size()](std::string_view typed) {
                return module.choices(name, index, typed);
            };
        }
        command.arguments.push_back(std::move(argument));
    }
    command.run = [&module, name = command.name](const Values &values, const CommandOutput &) {
        module.run(name, values);
    };
    if (const std::string refusal = module.refusal(command); !refusal.empty()) {
        return luaL_error(state, "cannot define the command '%s': %s", command.name.c_str(),
                          refusal.c_str());
    }
    module.define(std::move(command));
    return 0;
}

// debug_print(text): to the console, and the log
int debug_print(lua_State *state) {
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, 1, &length);
    module_of(state).print({text, length});
    return 0;
}

constexpr game::ModuleNative native_functions[] = {
    {"debug_connect", debug_connect},
    {"debug_define_command", debug_define_command},
    {"debug_print", debug_print},
};

std::span<const game::ModuleNative> ScriptModule::natives() const { return native_functions; }

} // namespace

ScriptCommands::ScriptCommands(CommandRegistry &commands,
                               const std::unique_ptr<game::GameRuntime> &runtime)
    : shared_(std::make_shared<Shared>(Shared{commands, runtime})) {}

game::RuntimeModuleFactory ScriptCommands::module_factory() const {
    return [shared = shared_] { return std::make_unique<ScriptModule>(shared); };
}

void ScriptCommands::adopt() {
    if (shared_->latest == nullptr || shared_->latest == shared_->active) {
        return;
    }
    if (shared_->active != nullptr) {
        shared_->active->withdraw();
    }
    shared_->latest->activate();
}

} // namespace cogs::debug
