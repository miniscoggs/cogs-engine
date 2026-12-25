// cogs_headless: runs scripts with no window, GPU or audio.
//
//     cogs_headless test <bundle.lua> [--filter <text>]
//     cogs_headless replay <bundle.lua> <file.json> [--expect-fixed]
//
// test runs a test bundle built by cogs_add_script_tests: prints one line per failure with its
// TypeScript location, then a count. Exits 0 only when at least one test ran and all passed. The
// bundle's map (<bundle.lua>.map) is used when present; its sources resolve against the bundle's
// directory as given, so run from the repository root with a repo-relative path to get
// repo-relative .ts paths.
//
// replay plays a saved replay or report through the bundle's runReplay export, made with replayFile
// from @cogs/engine. For a replay that returns the final state as deterministic text, and "final
// state hash <16 hex digits>" (FNV-1a, 64 bits, of that text) is printed: exits 0 when it ran. For a
// report it prints how it went itself: exits 0 when the final state is the report's and, with
// --expect-fixed, the action the report's error is about is now accepted.

#include "cogs/core/asset_id.h"
#include "cogs/core/version.h"
#include "cogs/script/script_access.h"
#include "cogs/script/script_host.h"
#include "cogs/script/source_map.h"

#include <lauxlib.h>
#include <lua.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace {

constexpr int exit_failed = 1;
constexpr int exit_usage = 2;

std::optional<std::string> read_file(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

// "a/b/tests.lua" -> {"a/b", "tests.lua"}; either separator, since Windows paths may use both
std::pair<std::string, std::string> split_path(const std::string &path) {
    std::size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos) {
        return {"", path};
    }
    std::string directory = path.substr(0, slash);
    for (char &character : directory) {
        if (character == '\\') {
            character = '/';
        }
    }
    return {directory, path.substr(slash + 1)};
}

int usage() {
    std::fprintf(stderr, "usage: cogs_headless test <bundle.lua> [--filter <text>]\n"
                         "       cogs_headless replay <bundle.lua> <file.json> "
                         "[--expect-fixed]\n");
    return exit_usage;
}

// Loads a bundle, with its map when there is one, into host; false (already reported) on failure.
bool load_bundle(cogs::script::ScriptHost &host, const std::string &bundle_path) {
    std::optional<std::string> source = read_file(bundle_path);
    if (!source) {
        std::fprintf(stderr, "cogs_headless: cannot read %s\n", bundle_path.c_str());
        return false;
    }
    auto [directory, chunk_name] = split_path(bundle_path);
    if (std::optional<std::string> map_json = read_file(bundle_path + ".map")) {
        std::string error;
        std::optional<cogs::script::SourceMap> map =
            cogs::script::SourceMap::parse(*map_json, directory, error);
        if (!map) {
            std::fprintf(stderr, "cogs_headless: ignoring %s.map: %s\n", bundle_path.c_str(),
                         error.c_str());
        }
        host.set_source_map(std::move(map));
    }

    // the host logs a failed load or call itself, with its traceback
    return host.load(*source, chunk_name).ok();
}

int storage_checksum(lua_State *state) {
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, 1, &length);
    std::array<char, 17> digits{};
    std::snprintf(digits.data(), digits.size(), "%016llx",
                  static_cast<unsigned long long>(cogs::fnv1a64({text, length})));
    lua_pushstring(state, digits.data());
    return 1;
}

int app_engine_version(lua_State *state) {
    lua_pushstring(state, cogs::version());
    return 1;
}

// The natives that reading a report calls, which are otherwise the game runtime's.
void add_report_natives(cogs::script::ScriptHost &host) {
    lua_State *state = cogs::script::ScriptHostAccess::state(host);
    lua_getglobal(state, "cogs_native");
    lua_pushcfunction(state, storage_checksum);
    lua_setfield(state, -2, "storage_checksum");
    lua_pushcfunction(state, app_engine_version);
    lua_setfield(state, -2, "app_engine_version");
    lua_pop(state, 1);
}

int run_replay(const std::string &bundle_path, const std::string &replay_path, bool expect_fixed) {
    std::optional<std::string> replay = read_file(replay_path);
    if (!replay) {
        std::fprintf(stderr, "cogs_headless: cannot read %s\n", replay_path.c_str());
        return exit_failed;
    }
    cogs::script::ScriptHost host;
    add_report_natives(host);
    if (!load_bundle(host, bundle_path)) {
        return exit_failed;
    }
    const std::array<cogs::script::ScriptValue, 2> arguments = {std::move(*replay), expect_fixed};
    cogs::script::ScriptResult result = host.call("runReplay", arguments);
    if (!result.ok()) {
        return exit_failed;
    }
    if (const auto *passed = std::get_if<bool>(&result.value)) { // a report
        return *passed ? 0 : exit_failed;
    }
    const auto *state = std::get_if<std::string>(&result.value);
    if (state == nullptr) {
        std::fprintf(stderr, "cogs_headless: runReplay did not return the state as text\n");
        return exit_failed;
    }
    std::printf("final state hash %016llx\n", static_cast<unsigned long long>(cogs::fnv1a64(*state)));
    return 0;
}

int run_tests(const std::string &bundle_path, const std::string &filter) {
    cogs::script::ScriptHost host;
    if (!load_bundle(host, bundle_path)) {
        return exit_failed;
    }
    cogs::script::ScriptValue filter_value{filter};
    cogs::script::ScriptResult ran = host.call("runTests", {&filter_value, 1});
    if (!ran.ok()) {
        return exit_failed;
    }
    std::int64_t ran_count = 0;
    if (const auto *integer = std::get_if<std::int64_t>(&ran.value)) {
        ran_count = *integer;
    } else if (const auto *number = std::get_if<double>(&ran.value)) {
        ran_count = static_cast<std::int64_t>(*number);
    }

    std::int64_t failed_count = 0;
    for (;;) {
        cogs::script::ScriptResult failure = host.call("nextFailure");
        if (!failure.ok()) {
            return exit_failed;
        }
        const auto *line = std::get_if<std::string>(&failure.value);
        if (line == nullptr) {
            break;
        }
        std::printf("FAIL %s\n", line->c_str());
        ++failed_count;
    }

    if (ran_count == 0) {
        std::printf("no tests ran%s%s\n", filter.empty() ? "" : " matching ",
                    filter.c_str());
        return exit_failed;
    }
    std::printf("%lld passed, %lld failed\n", static_cast<long long>(ran_count - failed_count),
                static_cast<long long>(failed_count));
    return failed_count == 0 ? 0 : exit_failed;
}

} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> arguments(argv + 1, argv + argc);
    const bool expect_fixed = arguments.size() == 4 && arguments[3] == "--expect-fixed";
    if ((arguments.size() == 3 || expect_fixed) && arguments[0] == "replay") {
        int code = run_replay(arguments[1], arguments[2], expect_fixed);
        std::fflush(stdout);
        return code;
    }
    if (arguments.size() < 2 || arguments[0] != "test") {
        return usage();
    }
    std::string filter;
    for (std::size_t index = 2; index < arguments.size(); ++index) {
        if (arguments[index] == "--filter" && index + 1 < arguments.size()) {
            filter = arguments[++index];
        } else {
            return usage();
        }
    }
    int code = run_tests(arguments[1], filter);
    std::fflush(stdout);
    return code;
}
