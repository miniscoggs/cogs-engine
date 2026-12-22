#include "cogs/script/script_access.h"
#include "cogs/script/script_host.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <doctest/doctest.h>
#include <sol/sol.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using cogs::script::ScriptHost;
using cogs::script::ScriptResult;
using cogs::script::ScriptValue;

namespace {

const std::string fixtures = std::string(COGS_TEST_FIXTURES_DIR) + "/script";

std::string read_file(const std::string &path) {
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    REQUIRE(data != nullptr);
    std::string text(static_cast<const char *>(data), size);
    SDL_free(data);
    return text;
}

std::string read_fixture(const std::string &name) { return read_file(fixtures + "/" + name); }

void load_or_fail(ScriptHost &host, std::string_view source, std::string_view chunk_name) {
    ScriptResult loaded = host.load(source, chunk_name);
    std::string message = loaded.error ? loaded.error->message : "";
    INFO(message);
    REQUIRE(loaded.ok());
}

ScriptValue call_or_fail(ScriptHost &host, std::string_view function,
                         std::vector<ScriptValue> arguments = {}) {
    ScriptResult result = host.call(function, arguments);
    std::string message = result.error ? result.error->message : "";
    INFO(message);
    REQUIRE(result.ok());
    return result.value;
}

// Fails allocations that would take it past a byte limit.
class LimitedAllocator final : public cogs::Allocator {
  public:
    explicit LimitedAllocator(std::size_t limit) : limit_(limit) {}

    void *allocate(std::size_t size, std::size_t alignment) override {
        if (size > limit_ - used_) {
            return nullptr;
        }
        void *block = cogs::heap_allocator().allocate(size, alignment);
        used_ += block != nullptr ? size : 0;
        return block;
    }
    void deallocate(void *block, std::size_t size, std::size_t alignment) override {
        cogs::heap_allocator().deallocate(block, size, alignment);
        used_ -= size;
    }

    std::size_t used() const { return used_; }

  private:
    std::size_t limit_;
    std::size_t used_ = 0;
};

// Collects SDL_Log lines while alive.
class LogCapture {
  public:
    LogCapture() {
        SDL_GetLogOutputFunction(&previous_, &previous_data_);
        SDL_SetLogOutputFunction(capture, this);
    }
    ~LogCapture() { SDL_SetLogOutputFunction(previous_, previous_data_); }
    LogCapture(const LogCapture &) = delete;
    LogCapture &operator=(const LogCapture &) = delete;

    const std::vector<std::string> &lines() const { return lines_; }

  private:
    static void SDLCALL capture(void *user_data, int, SDL_LogPriority, const char *message) {
        static_cast<LogCapture *>(user_data)->lines_.emplace_back(message);
    }

    SDL_LogOutputFunction previous_ = nullptr;
    void *previous_data_ = nullptr;
    std::vector<std::string> lines_;
};

constexpr const char *echo_bundle = R"(
local exports = {}
function exports.echo(value) return value end
function exports.half(value) return value / 2 end
function exports.kind(value) return math.type(value) or type(value) end
function exports.table() return {} end
return exports
)";

} // namespace

TEST_CASE("values cross both ways, a 64-bit handle included") {
    ScriptHost host;
    load_or_fail(host, echo_bundle, "echo.lua");

    constexpr std::int64_t handle = (std::int64_t{1} << 60) + 7; // above 2^53, so not a double
    CHECK(std::get<std::int64_t>(call_or_fail(host, "echo", {handle})) == handle);
    CHECK(std::get<std::int64_t>(call_or_fail(host, "echo", {std::int64_t{-3}})) == -3);
    CHECK(std::get<std::string>(call_or_fail(host, "kind", {handle})) == "integer");
    CHECK(std::get<double>(call_or_fail(host, "echo", {2.5})) == 2.5);
    CHECK(std::get<bool>(call_or_fail(host, "echo", {true})));
    CHECK(std::holds_alternative<std::monostate>(call_or_fail(host, "echo", {ScriptValue{}})));
    std::string with_zero("a\0b", 3);
    CHECK(std::get<std::string>(call_or_fail(host, "echo", {with_zero})) == with_zero);
    // Lua's / always gives a float
    CHECK(std::get<double>(call_or_fail(host, "half", {std::int64_t{6}})) == 3.0);

    ScriptResult table = host.call("table");
    REQUIRE_FALSE(table.ok());
    CHECK(table.error->message.find("table") != std::string::npos);
}

TEST_CASE("only the safe libraries are open") {
    ScriptHost host;
    load_or_fail(host, R"(
return { missing = function()
    local names = {}
    for _, name in ipairs({ "dofile", "loadfile", "load", "collectgarbage", "require", "io", "os",
                            "package", "debug" }) do
        if _G[name] ~= nil then names[#names + 1] = name end
    end
    return table.concat(names, ",") .. "|" .. type(string.format) .. type(coroutine.wrap) ..
        type(utf8.char) .. type(math.floor) .. type(table.insert)
end }
)",
                 "libs.lua");
    CHECK(std::get<std::string>(call_or_fail(host, "missing")) ==
          "|functionfunctionfunctionfunctionfunction");
}

TEST_CASE("a string error comes back with its line, a traceback and the call's label") {
    ScriptHost host;
    load_or_fail(host, "return {\nfail = function() error('plain failure') end\n}", "fail.lua");

    ScriptResult result = host.call("fail");
    REQUIRE_FALSE(result.ok());
    CHECK(result.error->label == "call fail");
    CHECK(result.error->message == "fail.lua:2: plain failure");
    CHECK(result.error->traceback.starts_with("stack traceback:"));
    CHECK(result.error->traceback.find("fail.lua:2:") != std::string::npos);

    ScriptResult absent = host.call("absent");
    REQUIRE_FALSE(absent.ok());
    CHECK(absent.error->message == "the bundle exports no function 'absent'");
    CHECK(host.call("fail").error->message == "fail.lua:2: plain failure"); // still usable
}

TEST_CASE("a table error uses its __tostring") {
    ScriptHost host;
    load_or_fail(host, R"(
return { fail = function()
    error(setmetatable({}, { __tostring = function() return "custom text" end }))
end }
)",
                 "table.lua");
    ScriptResult result = host.call("fail");
    REQUIRE_FALSE(result.ok());
    CHECK(result.error->message == "custom text");
}

TEST_CASE("a load that fails reports the chunk") {
    ScriptHost host;
    ScriptResult syntax = host.load("return {", "bad.lua");
    REQUIRE_FALSE(syntax.ok());
    CHECK(syntax.error->label == "load bad.lua");
    CHECK(syntax.error->message.find("bad.lua:1:") != std::string::npos);

    ScriptResult not_table = host.load("return 1", "number.lua");
    REQUIRE_FALSE(not_table.ok());
    CHECK(not_table.error->message.find("not a table") != std::string::npos);
    CHECK_FALSE(host.call("anything").ok()); // nothing was loaded
}

TEST_CASE("a TSTL bundle runs without a global require and its errors name TypeScript lines") {
    ScriptHost host;
    std::string error;
    std::optional<cogs::script::SourceMap> map = cogs::script::SourceMap::parse(
        read_fixture("out/bundle.lua.map"), "tests/fixtures/script/out", error);
    INFO(error);
    REQUIRE(map.has_value());
    host.set_source_map(std::move(map));
    load_or_fail(host, read_fixture("out/bundle.lua"), "bundle.lua");

    CHECK(std::get<std::int64_t>(call_or_fail(host, "total")) == 6);
    CHECK_FALSE(std::get<bool>(call_or_fail(host, "hasGlobalRequire")));
    CHECK(std::get<std::int64_t>(call_or_fail(host, "move", {std::int64_t{4}})) == 8);

    ScriptResult thrown = host.call("move", std::vector<ScriptValue>{std::int64_t{-1}});
    REQUIRE_FALSE(thrown.ok());
    CHECK(thrown.error->message == "Error: steps must not be negative, got -1");
    INFO(thrown.error->traceback);
    CHECK(thrown.error->traceback.find("tests/fixtures/script/src/rules.ts:11:") !=
          std::string::npos);
    CHECK(thrown.error->traceback.find("tests/fixtures/script/src/main.ts:8:") !=
          std::string::npos);
}

TEST_CASE("a Lua error unwinding through C++ runs its destructors") {
    struct Guard {
        bool *destroyed;
        ~Guard() { *destroyed = true; }
    };
    ScriptHost host;
    bool destroyed = false;
    sol::state_view lua(cogs::script::ScriptHostAccess::state(host));
    lua.set_function("guarded", [&destroyed](sol::unsafe_function callback) {
        Guard guard{&destroyed};
        callback(); // unprotected, so the error unwinds through this frame
    });
    load_or_fail(host, R"(
return { run = function() guarded(function() error("from the callback") end) end }
)",
                 "unwind.lua");

    ScriptResult result = host.call("run");
    REQUIRE_FALSE(result.ok());
    CHECK(destroyed);
    CHECK(result.error->message.find("from the callback") != std::string::npos);
}

TEST_CASE("a C++ exception from a native becomes a script error") {
    ScriptHost host;
    sol::state_view lua(cogs::script::ScriptHostAccess::state(host));
    lua.set_function("explode", [] { throw std::runtime_error("native kaput"); });
    load_or_fail(host, "return { run = function() explode() end }", "native.lua");

    ScriptResult result = host.call("run");
    REQUIRE_FALSE(result.ok());
    CHECK(result.error->message.find("native kaput") != std::string::npos);
}

TEST_CASE("a runaway allocation against a limited allocator is an error, not a crash") {
    LimitedAllocator limited(1024 * 1024);
    {
        ScriptHost host(limited);
        load_or_fail(host, R"(
return {
    runaway = function() local list = {} for index = 1, 1e9 do list[index] = index end end,
    small = function() return #string.rep("x", 10) end,
}
)",
                     "runaway.lua");
        ScriptResult result = host.call("runaway");
        REQUIRE_FALSE(result.ok());
        CHECK(result.error->message == "not enough memory");

        host.collect_full();
        CHECK(std::get<std::int64_t>(call_or_fail(host, "small")) == 10); // still usable
    }
    CHECK(limited.used() == 0);
}

TEST_CASE("two hosts do not share globals") {
    constexpr const char *bundle = R"(
return {
    set = function(value) shared = value end,
    get = function() return shared end,
}
)";
    ScriptHost first;
    ScriptHost second;
    load_or_fail(first, bundle, "first.lua");
    load_or_fail(second, bundle, "second.lua");

    call_or_fail(first, "set", {std::int64_t{42}});
    CHECK(std::get<std::int64_t>(call_or_fail(first, "get")) == 42);
    CHECK(std::holds_alternative<std::monostate>(call_or_fail(second, "get")));
}

TEST_CASE("a host's memory is counted as scripts and returns to the baseline") {
    cogs::MemoryTracker tracker;
    cogs::TrackedAllocator allocator(cogs::MemCategory::scripts, cogs::heap_allocator(), &tracker);
    {
        ScriptHost host(allocator);
        load_or_fail(host, echo_bundle, "echo.lua");
        call_or_fail(host, "echo", {std::string(1000, 'x')});
        CHECK(tracker.stats(cogs::MemCategory::scripts).current_bytes > 0);
        CHECK(host.memory_bytes() == tracker.stats(cogs::MemCategory::scripts).current_bytes);
    }
    cogs::CategoryStats scripts = tracker.stats(cogs::MemCategory::scripts);
    CHECK(scripts.current_bytes == 0);
    CHECK(scripts.current_allocations == 0);
    CHECK(scripts.peak_bytes > 0);
}

TEST_CASE("collection steps stay within their budget and a full collection frees garbage") {
    ScriptHost host;
    load_or_fail(host, R"(
return { churn = function() for index = 1, 10000 do local garbage = { index } end end }
)",
                 "churn.lua");
    std::uint64_t now = 0;
    int clock_reads = 0;
    cogs::script::NowFunction clock = [&] {
        ++clock_reads;
        return now += 100;
    };

    CHECK_FALSE(host.collect_step(0, clock)); // no budget, no step
    CHECK(clock_reads == 2);
    CHECK(host.collect_step(1000, clock)); // a generational step is a whole minor collection

    call_or_fail(host, "churn");
    std::size_t before = host.memory_bytes();
    host.collect_full();
    CHECK(host.memory_bytes() < before);
}

TEST_CASE("print and errors are logged once each") {
    ScriptHost host;
    load_or_fail(host, R"(
return {
    say = function() print("hello", 1, nil, 2.5) end,
    fail = function() error("logged") end,
}
)",
                 "log.lua");
    LogCapture capture;
    call_or_fail(host, "say");
    REQUIRE(capture.lines().size() == 1);
    CHECK(capture.lines()[0] == "hello\t1\tnil\t2.5");

    CHECK_FALSE(host.call("fail").ok());
    REQUIRE(capture.lines().size() == 2);
    CHECK(capture.lines()[1].find("call fail failed: log.lua:4: logged") != std::string::npos);
}

TEST_CASE("a script project built by cogs_add_scripts runs and its errors name TypeScript lines") {
    const std::string bundle_dir = COGS_TEST_SCRIPTS_DIR;
    ScriptHost host;
    std::string error;
    std::optional<cogs::script::SourceMap> map = cogs::script::SourceMap::parse(
        read_file(bundle_dir + "/fixture.lua.map"), COGS_TEST_SCRIPT_MAP_DIR, error);
    INFO(error);
    REQUIRE(map.has_value());
    host.set_source_map(std::move(map));
    load_or_fail(host, read_file(bundle_dir + "/fixture.lua"), "fixture.lua");

    {
        LogCapture capture;
        CHECK(std::get<std::string>(call_or_fail(host, "describe", {std::string("six")})) ==
              "tally six: 12");
        REQUIRE(capture.lines().size() == 1); // through @cogs/engine's log and cogs_native
        CHECK(capture.lines()[0] == "tally six: 12");
    }
    CHECK(std::get<std::int64_t>(call_or_fail(host, "validate", {std::int64_t{5}})) == 2);

    ScriptResult thrown = host.call("validate", std::vector<ScriptValue>{std::int64_t{-1}});
    REQUIRE_FALSE(thrown.ok());
    CHECK(thrown.error->message == "Error: a tally needs positive values");
    INFO(thrown.error->traceback);
    CHECK(thrown.error->traceback.find("tests/fixtures/scripts/src/rules/tally.ts:29:") !=
          std::string::npos);
    CHECK(thrown.error->traceback.find("tests/fixtures/scripts/src/main.ts:19:") !=
          std::string::npos);
}

TEST_CASE("cogs_native.guard returns nothing on success, and the message and traceback on failure") {
    ScriptHost host;
    load_or_fail(host, R"(
        local function boom() error("boom") end
        return {
            fine = function() return cogs_native.guard(function() end) == nil end,
            message = function() return (cogs_native.guard(boom)) end,
            traceback = function() return (select(2, cogs_native.guard(boom))) end,
            arguments = function()
                local sum
                cogs_native.guard(function(left, right) sum = left + right end, 2, 3)
                return sum
            end,
            after = function() return 7 end,
        }
    )", "guarded.lua");
    CHECK(std::get<bool>(call_or_fail(host, "fine")));
    CHECK(std::get<std::string>(call_or_fail(host, "message")) == "guarded.lua:2: boom");
    std::string traceback = std::get<std::string>(call_or_fail(host, "traceback"));
    CHECK(traceback.starts_with("stack traceback:"));
    CHECK(traceback.find("guarded.lua:2: in") != std::string::npos);
    CHECK(std::get<std::int64_t>(call_or_fail(host, "arguments")) == 5);
    CHECK(host.error_count() == 0); // the caller decides what a failure means
    // the state stays usable after a guarded failure
    CHECK(std::get<std::int64_t>(call_or_fail(host, "after")) == 7);
}

TEST_CASE("the latest error is kept, whether a call failed or it was reported") {
    ScriptHost host;
    CHECK_FALSE(host.last_error().has_value());
    load_or_fail(host, R"(
        return {
            fail = function() error("boom", 0) end,
            report = function() cogs_native.report_error("a hook", "bang", "stack traceback:") end,
        }
    )", "errors.lua");
    host.call("fail");
    REQUIRE(host.last_error().has_value());
    CHECK(host.last_error()->label == "call fail");
    CHECK(host.last_error()->message == "boom");
    call_or_fail(host, "report");
    CHECK(host.last_error()->label == "a hook");
    CHECK(host.last_error()->message == "bang");
    CHECK(host.error_count() == 2);
}
