#pragma once

#include "cogs/core/memory.h"
#include "cogs/script/source_map.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace cogs::script {

// A value crossing between C++ and a script: nil, boolean, integer, number or string. Integers
// keep all 64 bits, so a packed handle survives the trip.
using ScriptValue = std::variant<std::monostate, bool, std::int64_t, double, std::string>;

struct ScriptError {
    std::string label;     // what was being called, eg "call update" or "load main.lua"
    std::string message;   // with TypeScript lines when the host has a source map
    std::string traceback; // "stack traceback:" and one frame per line; empty for out of memory
};

struct ScriptResult {
    ScriptValue value;
    std::optional<ScriptError> error;

    bool ok() const { return !error.has_value(); }
};

using NowFunction = std::function<std::uint64_t()>; // a monotonic clock, nanoseconds

// One Lua state, with its own globals, running one bundle. Every call into the script is
// protected: a failure comes back as a ScriptError, logged once, and the state stays usable.
// Not thread-safe; any number of hosts may exist side by side.
class ScriptHost {
  public:
    // Throws std::bad_alloc when allocator cannot hold even an empty state.
    explicit ScriptHost(Allocator &allocator = memory::allocator(MemCategory::scripts));
    ~ScriptHost();
    ScriptHost(const ScriptHost &) = delete;
    ScriptHost &operator=(const ScriptHost &) = delete;

    // Runs a bundle (Lua source text) and keeps the table it returns as the exports. chunk_name
    // labels its lines in errors, eg "main.lua"; Lua shortens names over 59 characters.
    ScriptResult load(std::string_view source, std::string_view chunk_name);

    // Calls an exported function and returns its first result.
    ScriptResult call(std::string_view function, std::span<const ScriptValue> arguments = {});

    // Rewrites the loaded chunk's lines in later errors to the map's TypeScript lines.
    void set_source_map(std::optional<SourceMap> map);

    // Runs collector steps until budget_ns has passed or a cycle ends, which in generational mode
    // is every step (one minor collection). True when a cycle ended.
    bool collect_step(std::uint64_t budget_ns);
    bool collect_step(std::uint64_t budget_ns, const NowFunction &now_ns);
    void collect_full();

    std::size_t memory_bytes() const; // what Lua has allocated, as it counts it
    // Errors logged so far: failed loads and calls, and what was given to report_error() here or
    // in the script.
    std::uint64_t error_count() const;
    const std::optional<ScriptError> &last_error() const; // the latest of those
    // Logs, counts and keeps an error found outside a call, eg a bundle that cannot be read.
    void report_error(ScriptError error);

  private:
    friend struct ScriptHostAccess;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cogs::script
