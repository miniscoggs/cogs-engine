// cogs_headless: runs scripts with no window, GPU or audio.
//
//     cogs_headless test <bundle.lua> [--filter <text>]
//
// Runs a test bundle built by cogs_add_script_tests: prints one line per failure with its
// TypeScript location, then a count. Exits 0 only when at least one test ran and all passed. The
// bundle's map (<bundle.lua>.map) is used when present; its sources resolve against the bundle's
// directory as given, so run from the repository root with a repo-relative path to get
// repo-relative .ts paths.

#include "cogs/script/script_host.h"
#include "cogs/script/source_map.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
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
    std::fprintf(stderr, "usage: cogs_headless test <bundle.lua> [--filter <text>]\n");
    return exit_usage;
}

int run_tests(const std::string &bundle_path, const std::string &filter) {
    std::optional<std::string> source = read_file(bundle_path);
    if (!source) {
        std::fprintf(stderr, "cogs_headless: cannot read %s\n", bundle_path.c_str());
        return exit_failed;
    }
    auto [directory, chunk_name] = split_path(bundle_path);

    cogs::script::ScriptHost host;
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
    if (!host.load(*source, chunk_name).ok()) {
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
