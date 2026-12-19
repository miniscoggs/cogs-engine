#include "cogs/script/script_access.h"
#include "cogs/script/script_host.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_timer.h>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <sol/sol.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <new>
#include <unordered_map>

namespace cogs::script {

namespace {

constexpr std::size_t lua_alignment = alignof(std::max_align_t);

// globals the base library brings that let a script reach files, compile code or drive the GC
constexpr const char *removed_globals[] = {"dofile", "loadfile", "load", "collectgarbage"};

struct HostState {
    Allocator *allocator = nullptr;
    // blocks Lua shrank while the allocator was full: Lua now thinks they are smaller
    std::unordered_map<void *, std::size_t> unshrunk_sizes;
    lua_State *state = nullptr;
    int exports_ref = LUA_NOREF;
    std::string chunk_name;
    std::optional<SourceMap> source_map;
    std::string pending_traceback; // written by the message handler during a protected call
    bool generational = true;
    std::uint64_t error_count = 0;

    static HostState &of(lua_State *state) {
        void *user_data = nullptr;
        lua_getallocf(state, &user_data);
        return *static_cast<HostState *>(user_data);
    }

    std::size_t true_size(void *block, std::size_t lua_size) {
        if (unshrunk_sizes.empty()) {
            return lua_size;
        }
        auto found = unshrunk_sizes.find(block);
        if (found == unshrunk_sizes.end()) {
            return lua_size;
        }
        std::size_t size = found->second;
        unshrunk_sizes.erase(found);
        return size;
    }

    // Allocator has no reallocate, so a resize is allocate, copy and free.
    static void *allocate(void *user_data, void *block, std::size_t old_size,
                          std::size_t new_size) {
        HostState &impl = *static_cast<HostState *>(user_data);
        if (block == nullptr) {
            old_size = 0; // Lua passes the new object's type here, not a size
        } else {
            old_size = impl.true_size(block, old_size);
        }
        if (new_size == 0) {
            if (block != nullptr) {
                impl.allocator->deallocate(block, old_size, lua_alignment);
            }
            return nullptr;
        }
        void *resized = impl.allocator->allocate(new_size, lua_alignment);
        if (resized == nullptr) {
            if (block != nullptr && new_size <= old_size) {
                // Lua assumes a shrink cannot fail, so keep the block and remember its real size
                try {
                    impl.unshrunk_sizes[block] = old_size;
                } catch (const std::bad_alloc &) {
                    // the tracker undercounts this block's release; it is still freed
                }
                return block;
            }
            return nullptr;
        }
        if (block != nullptr) {
            std::memcpy(resized, block, std::min(old_size, new_size));
            impl.allocator->deallocate(block, old_size, lua_alignment);
        }
        return resized;
    }

    // Maps, logs and counts a failure.
    ScriptError error(std::string label, std::string message, std::string traceback) {
        ++error_count;
        if (source_map) {
            message = source_map->rewrite(message, chunk_name);
            traceback = source_map->rewrite(traceback, chunk_name);
        }
        ScriptError script_error{std::move(label), std::move(message), std::move(traceback)};
        SDL_Log("script: %s failed: %s%s%s", script_error.label.c_str(),
                script_error.message.c_str(), script_error.traceback.empty() ? "" : "\n",
                script_error.traceback.c_str());
        return script_error;
    }
};

// tostring that cannot fail: a TSTL Error's __tostring reads the debug library, which is not open
int safe_tostring(lua_State *state) {
    luaL_tolstring(state, 1, nullptr);
    return 1;
}

void push_error_text(lua_State *state, int index) {
    index = lua_absindex(state, index);
    if (lua_type(state, index) == LUA_TSTRING) {
        lua_pushvalue(state, index);
        return;
    }
    lua_pushcfunction(state, safe_tostring);
    lua_pushvalue(state, index);
    if (lua_pcall(state, 1, 1, 0) == LUA_OK) {
        return;
    }
    lua_pop(state, 1);
    if (lua_type(state, index) == LUA_TTABLE &&
        lua_getfield(state, index, "message") == LUA_TSTRING) {
        if (lua_getfield(state, index, "name") == LUA_TSTRING) { // a TSTL Error, eg "Error: ..."
            lua_pushliteral(state, ": ");
            lua_rotate(state, -3, -1); // name, ": ", message
            lua_concat(state, 3);
        } else {
            lua_pop(state, 1);
        }
        return;
    }
    lua_pop(state, 1);
    lua_pushfstring(state, "(error object is a %s value)", luaL_typename(state, index));
}

int message_handler(lua_State *state) {
    push_error_text(state, 1);
    luaL_traceback(state, state, nullptr, 1);
    try {
        HostState &impl = HostState::of(state);
        impl.pending_traceback.assign(lua_tostring(state, -1));
    } catch (const std::bad_alloc &) {
        // the error still reports, without its traceback
    }
    lua_pop(state, 1);
    return 1;
}

int print_to_log(lua_State *state) {
    int count = lua_gettop(state);
    luaL_Buffer buffer;
    luaL_buffinit(state, &buffer);
    for (int index = 1; index <= count; ++index) {
        if (index > 1) {
            luaL_addchar(&buffer, '\t');
        }
        luaL_tolstring(state, index, nullptr);
        luaL_addvalue(&buffer);
    }
    luaL_pushresult(&buffer);
    SDL_Log("%s", lua_tostring(state, -1));
    return 0;
}

// The message of the error a failed lua_pcall left on the stack top.
std::string failure_message(lua_State *state, int status) {
    if (status == LUA_ERRMEM) {
        return "not enough memory";
    }
    if (lua_type(state, -1) == LUA_TSTRING) {
        return lua_tostring(state, -1);
    }
    return "a native function threw something other than a Lua error";
}

// cogs_native.guard(fn): calls fn protected; nothing when it returns, else one string, the error's
// message, a newline and its traceback, with the loaded chunk's lines rewritten to TypeScript.
// It does not log: the caller decides what a failure means.
// cogs_native.guard(label, fn, ...): calls fn(...) protected and returns whether it returned; a
// failure is logged under `label` with its TypeScript traceback and counted, as the host's own
// calls are.
int guard(lua_State *state) {
    HostState &impl = HostState::of(state);
    if (lua_type(state, 1) == LUA_TSTRING) {
        luaL_checktype(state, 2, LUA_TFUNCTION);
        int argument_count = lua_gettop(state) - 2;
        lua_pushcfunction(state, message_handler);
        lua_insert(state, 2); // label, handler, fn, arguments
        impl.pending_traceback.clear();
        int status = lua_pcall(state, argument_count, 0, 2);
        if (status != LUA_OK) {
            impl.error(lua_tostring(state, 1), failure_message(state, status),
                       std::move(impl.pending_traceback));
        }
        lua_pushboolean(state, status == LUA_OK ? 1 : 0);
        return 1;
    }
    luaL_checktype(state, 1, LUA_TFUNCTION);
    lua_settop(state, 1);
    lua_pushcfunction(state, message_handler);
    lua_insert(state, 1); // handler, fn
    impl.pending_traceback.clear();
    int status = lua_pcall(state, 0, 0, 1);
    if (status == LUA_OK) {
        return 0;
    }
    std::string message = failure_message(state, status);
    std::string traceback = std::move(impl.pending_traceback);
    if (impl.source_map) {
        message = impl.source_map->rewrite(message, impl.chunk_name);
        traceback = impl.source_map->rewrite(traceback, impl.chunk_name);
    }
    message.append("\n").append(traceback);
    lua_pushlstring(state, message.data(), message.size());
    return 1;
}

int panic(lua_State *state) {
    const char *message = lua_tostring(state, -1);
    SDL_Log("script: unprotected Lua error: %s", message != nullptr ? message : "?");
    return 0; // Lua aborts
}

// sol2 calls this when a native function throws; Lua then raises the pushed message
int native_exception_handler(lua_State *state, sol::optional<const std::exception &>,
                             sol::string_view description) {
    return sol::stack::push(state, description);
}

void open_libraries(lua_State *state) {
    const luaL_Reg libraries[] = {{LUA_GNAME, luaopen_base},
                                  {LUA_COLIBNAME, luaopen_coroutine},
                                  {LUA_STRLIBNAME, luaopen_string},
                                  {LUA_TABLIBNAME, luaopen_table},
                                  {LUA_MATHLIBNAME, luaopen_math},
                                  {LUA_UTF8LIBNAME, luaopen_utf8}};
    for (const luaL_Reg &library : libraries) {
        luaL_requiref(state, library.name, library.func, 1);
        lua_pop(state, 1);
    }
    for (const char *name : removed_globals) {
        lua_pushnil(state);
        lua_setglobal(state, name);
    }
    lua_register(state, "print", print_to_log);
    // the natives @cogs/engine wraps (packages/engine/src/native.d.ts)
    lua_newtable(state);
    lua_pushcfunction(state, print_to_log);
    lua_setfield(state, -2, "log");
    lua_pushcfunction(state, guard);
    lua_setfield(state, -2, "guard");
    lua_setglobal(state, "cogs_native");
    sol::state_view(state).set_exception_handler(native_exception_handler);
    lua_gc(state, LUA_GCGEN, 0, 0);
}

void push_value(lua_State *state, const ScriptValue &value) {
    std::visit(
        [state](const auto &held) {
            using Held = std::decay_t<decltype(held)>;
            if constexpr (std::is_same_v<Held, std::monostate>) {
                lua_pushnil(state);
            } else if constexpr (std::is_same_v<Held, bool>) {
                lua_pushboolean(state, held ? 1 : 0);
            } else if constexpr (std::is_same_v<Held, std::int64_t>) {
                lua_pushinteger(state, static_cast<lua_Integer>(held));
            } else if constexpr (std::is_same_v<Held, double>) {
                lua_pushnumber(state, static_cast<lua_Number>(held));
            } else {
                lua_pushlstring(state, held.data(), held.size());
            }
        },
        value);
}

// Reads without allocating in Lua: strings are taken only when already strings.
std::optional<ScriptValue> read_value(lua_State *state, int index) {
    switch (lua_type(state, index)) {
    case LUA_TNIL:
    case LUA_TNONE:
        return ScriptValue{};
    case LUA_TBOOLEAN:
        return ScriptValue{lua_toboolean(state, index) != 0};
    case LUA_TNUMBER:
        if (lua_isinteger(state, index)) {
            return ScriptValue{static_cast<std::int64_t>(lua_tointeger(state, index))};
        }
        return ScriptValue{static_cast<double>(lua_tonumber(state, index))};
    case LUA_TSTRING: {
        std::size_t length = 0;
        const char *text = lua_tolstring(state, index, &length);
        return ScriptValue{std::string(text, length)};
    }
    default:
        return std::nullopt;
    }
}

struct LoadRequest {
    std::string_view source;
    const char *chunk_name; // with Lua's "@" prefix
};

struct CallRequest {
    std::string_view function;
    std::span<const ScriptValue> arguments;
};

int run_load(lua_State *state) {
    const auto &request = *static_cast<const LoadRequest *>(lua_touserdata(state, 1));
    if (luaL_loadbufferx(state, request.source.data(), request.source.size(), request.chunk_name,
                         "t") != LUA_OK) {
        return lua_error(state);
    }
    lua_call(state, 0, 1);
    if (!lua_istable(state, -1)) {
        return luaL_error(state, "the bundle returned a %s, not a table of exports",
                          luaL_typename(state, -1));
    }
    HostState &impl = HostState::of(state);
    int reference = luaL_ref(state, LUA_REGISTRYINDEX);
    luaL_unref(state, LUA_REGISTRYINDEX, impl.exports_ref);
    impl.exports_ref = reference;
    return 0;
}

int run_call(lua_State *state) {
    const auto &request = *static_cast<const CallRequest *>(lua_touserdata(state, 1));
    HostState &impl = HostState::of(state);
    if (impl.exports_ref == LUA_NOREF) {
        return luaL_error(state, "no bundle is loaded");
    }
    lua_rawgeti(state, LUA_REGISTRYINDEX, impl.exports_ref);
    lua_pushlstring(state, request.function.data(), request.function.size());
    if (lua_gettable(state, -2) != LUA_TFUNCTION) {
        lua_pushliteral(state, "the bundle exports no function '");
        lua_pushlstring(state, request.function.data(), request.function.size());
        lua_pushliteral(state, "'");
        lua_concat(state, 3);
        return lua_error(state);
    }
    luaL_checkstack(state, static_cast<int>(request.arguments.size()), "too many arguments");
    for (const ScriptValue &argument : request.arguments) {
        push_value(state, argument);
    }
    lua_call(state, static_cast<int>(request.arguments.size()), 1);
    return 1;
}

int run_open_libraries(lua_State *state) {
    open_libraries(state);
    return 0;
}

// Runs function(request) protected; on success leaves its one result on the stack top.
std::optional<ScriptError> protected_run(HostState &impl, const std::string &label,
                                         lua_CFunction function, void *request) {
    lua_State *state = impl.state;
    int handler_index = lua_gettop(state) + 1;
    lua_pushcfunction(state, message_handler); // light C functions, so pushing cannot fail
    lua_pushcfunction(state, function);
    lua_pushlightuserdata(state, request);
    impl.pending_traceback.clear();
    int status = lua_pcall(state, 1, 1, handler_index);
    if (status == LUA_OK) {
        lua_remove(state, handler_index);
        return std::nullopt;
    }
    std::string message = failure_message(state, status);
    lua_settop(state, handler_index - 1);
    return impl.error(label, std::move(message), std::move(impl.pending_traceback));
}

} // namespace

struct ScriptHost::Impl : HostState {};

ScriptHost::ScriptHost(Allocator &allocator) : impl_(std::make_unique<Impl>()) {
    impl_->allocator = &allocator;
    impl_->state = lua_newstate(HostState::allocate, static_cast<HostState *>(impl_.get()));
    if (impl_->state == nullptr) {
        throw std::bad_alloc();
    }
    lua_atpanic(impl_->state, panic);
    if (protected_run(*impl_, "open libraries", run_open_libraries, nullptr)) {
        lua_close(impl_->state);
        throw std::bad_alloc();
    }
    lua_pop(impl_->state, 1);
}

ScriptHost::~ScriptHost() { lua_close(impl_->state); }

ScriptResult ScriptHost::load(std::string_view source, std::string_view chunk_name) {
    std::string label = "load " + std::string(chunk_name);
    std::string lua_chunk_name = "@" + std::string(chunk_name);
    impl_->chunk_name = chunk_name;
    LoadRequest request{source, lua_chunk_name.c_str()};
    ScriptResult result;
    result.error = protected_run(*impl_, label, run_load, &request);
    if (result.ok()) {
        lua_pop(impl_->state, 1);
    }
    return result;
}

ScriptResult ScriptHost::call(std::string_view function, std::span<const ScriptValue> arguments) {
    std::string label = "call " + std::string(function);
    CallRequest request{function, arguments};
    ScriptResult result;
    result.error = protected_run(*impl_, label, run_call, &request);
    if (!result.ok()) {
        return result;
    }
    std::optional<ScriptValue> value = read_value(impl_->state, -1);
    if (value) {
        result.value = std::move(*value);
    } else {
        result.error = impl_->error(label,
                                    std::string("returned a ") + luaL_typename(impl_->state, -1) +
                                        ", which cannot cross to C++",
                                    "");
    }
    lua_pop(impl_->state, 1);
    return result;
}

void ScriptHost::set_source_map(std::optional<SourceMap> map) { impl_->source_map = std::move(map); }

bool ScriptHost::collect_step(std::uint64_t budget_ns) {
    return collect_step(budget_ns, [] { return SDL_GetTicksNS(); });
}

bool ScriptHost::collect_step(std::uint64_t budget_ns, const NowFunction &now_ns) {
    for (std::uint64_t start = now_ns(); now_ns() - start < budget_ns;) {
        // a generational step is a whole minor collection, which Lua does not report as a cycle
        if (lua_gc(impl_->state, LUA_GCSTEP, 0) != 0 || impl_->generational) {
            return true;
        }
    }
    return false;
}

void ScriptHost::collect_full() { lua_gc(impl_->state, LUA_GCCOLLECT); }

std::size_t ScriptHost::memory_bytes() const {
    return static_cast<std::size_t>(lua_gc(impl_->state, LUA_GCCOUNT)) * 1024 +
           static_cast<std::size_t>(lua_gc(impl_->state, LUA_GCCOUNTB));
}

std::uint64_t ScriptHost::error_count() const { return impl_->error_count; }

lua_State *ScriptHostAccess::state(ScriptHost &host) { return host.impl_->state; }

std::optional<ScriptError> ScriptHostAccess::call(ScriptHost &host, std::string_view label,
                                                  int argument_count) {
    HostState &impl = *host.impl_;
    lua_State *state = impl.state;
    int handler_index = lua_gettop(state) - argument_count; // where the function is now
    lua_pushcfunction(state, message_handler);
    lua_insert(state, handler_index);
    impl.pending_traceback.clear();
    int status = lua_pcall(state, argument_count, 0, handler_index);
    if (status == LUA_OK) {
        lua_settop(state, handler_index - 1);
        return std::nullopt;
    }
    std::string message = failure_message(state, status);
    lua_settop(state, handler_index - 1);
    return impl.error(std::string(label), std::move(message), std::move(impl.pending_traceback));
}

} // namespace cogs::script
