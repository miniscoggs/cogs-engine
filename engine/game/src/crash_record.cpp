#include "cogs/game/crash_record.h"

#include "cogs/core/version.h"
#include "cogs/game/game_runtime.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <json.h>

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <vector>

namespace cogs::game {

namespace {

// The file is this line, then sections, each a line with its name and its length in bytes, those
// bytes and a line break. The last is `end`, without which the file is not whole.
constexpr std::string_view first_line = "cogs-crash 1\n";
constexpr std::string_view file_name = "crash.pending";
constexpr const char *corrupt_suffix = ".corrupt";

template <typename... Parts>
void write_section(crash::File &file, std::string_view name, Parts... parts) {
    file.write(name);
    file.write(" ");
    file.write(static_cast<std::uint64_t>((std::string_view(parts).size() + ... + 0)));
    file.write("\n");
    (file.write(std::string_view(parts)), ...);
    file.write("\n");
}

std::string section(std::string_view name, std::string_view text) {
    return std::string(name) + " " + std::to_string(text.size()) + "\n" + std::string(text) + "\n";
}

struct Sections {
    std::map<std::string, std::string_view, std::less<>> by_name; // all but the log
    std::vector<std::string> log;
};

// Nothing when the text is not a whole crash file.
std::optional<Sections> parse_sections(std::string_view text) {
    if (!text.starts_with(first_line)) {
        return std::nullopt;
    }
    text.remove_prefix(first_line.size());
    Sections sections;
    while (true) {
        const std::size_t line_end = text.find('\n');
        const std::string_view line = text.substr(0, line_end);
        const std::size_t space = line.find(' ');
        if (line_end == std::string_view::npos || space == std::string_view::npos) {
            return std::nullopt;
        }
        std::size_t length = 0;
        const char *const number_end = line.data() + line.size();
        const auto [parsed_to, problem] =
            std::from_chars(line.data() + space + 1, number_end, length);
        text.remove_prefix(line_end + 1);
        if (problem != std::errc() || parsed_to != number_end || length >= text.size() ||
            text[length] != '\n') {
            return std::nullopt;
        }
        const std::string_view name = line.substr(0, space);
        if (name == "end") {
            return sections;
        }
        if (name == "log") {
            sections.log.emplace_back(text.substr(0, length));
        } else {
            sections.by_name.emplace(name, text.substr(0, length));
        }
        text.remove_prefix(length + 1);
    }
}

struct FreeJson {
    void operator()(json_value_s *value) const { std::free(value); }
};

bool is_json(std::string_view text) {
    return std::unique_ptr<json_value_s, FreeJson>(json_parse(text.data(), text.size())) != nullptr;
}

// The report of a crash file's text, or nothing when it cannot be read. A crash that damaged the
// game's text leaves a whole file that is not JSON.
std::optional<std::string> crash_report_text(std::string_view text, std::int64_t crashed_at) {
    const std::optional<Sections> sections = parse_sections(text);
    if (!sections) {
        return std::nullopt;
    }
    bool is_complete = true;
    const auto part = [&](std::string_view name) {
        const auto found = sections->by_name.find(name);
        is_complete = is_complete && found != sections->by_name.end();
        return found != sections->by_name.end() ? found->second : std::string_view();
    };
    const script::ScriptError error{"crash", std::string(part("what")), ""};
    ReportText report;
    report.game_id = part("game-id");
    report.game_version = part("game-version");
    report.engine_version = part("engine-version");
    report.build = part("build");
    report.reason = "crash";
    report.game = part("game");
    report.state = part("state");
    report.ticks = part("ticks");
    report.dev_only = part("dev-only") == "true";
    report.error = &error;
    report.log = sections->log;
    report.saved_at = crashed_at;
    if (!is_complete) {
        return std::nullopt;
    }
    std::string written = report_text(report);
    return is_json(written) ? std::optional(std::move(written)) : std::nullopt;
}

std::optional<std::string> read_text(const std::string &path) {
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    if (data == nullptr) {
        return std::nullopt;
    }
    std::string text(static_cast<const char *>(data), size);
    SDL_free(data);
    return text;
}

} // namespace

void CrashRecord::start(const GameSetup &setup, std::string_view script_hash,
                        const std::string &folder) {
    if (!crash::installed()) {
        return;
    }
    crash::clear_target(this);
    prepare(setup, script_hash);
    SDL_CreateDirectory(folder.c_str()); // else made by the first file kept in it
    crash::set_target(storage::Storage(folder).path(file_name), write, this);
}

void CrashRecord::prepare(const GameSetup &setup, std::string_view script_hash) {
    build_sections_ = section("game-id", setup.id) + section("game-version", setup.version) +
                      section("engine-version", version()) +
                      section("build", build_text(setup, script_hash));
}

void CrashRecord::write(const void *context, crash::File &file, std::string_view what) {
    const auto &record = *static_cast<const CrashRecord *>(context);
    const BlackBox &box = record.box_;
    if (!box.complete()) {
        return;
    }
    file.write(first_line);
    file.write(record.build_sections_);
    write_section(file, "what", what);
    write_section(file, "dev-only", box.dev_only() ? "true" : "false");
    write_section(file, "ticks", box.ticks_text());
    write_section(file, "state", box.snapshot_state());
    const auto pieces = box.pieces();
    write_section(file, "game", pieces[0], pieces[1], pieces[2], pieces[3], pieces[4], pieces[5],
                  pieces[6]);
    if (record.log_tail_ != nullptr) {
        for (std::size_t index = 0; index < record.log_tail_->unlocked_count(); ++index) {
            write_section(file, "log", record.log_tail_->unlocked_line(index));
        }
    }
    write_section(file, "end");
}

bool has_crash_file(const std::string &folder) {
    return SDL_GetPathInfo(storage::Storage(folder).path(file_name).c_str(), nullptr);
}

std::optional<std::string> report_last_crash(storage::Storage &files) {
    const std::string path = files.path(file_name);
    SDL_PathInfo info{};
    SDL_GetPathInfo(path.c_str(), &info);
    const std::int64_t crashed_at = SDL_NS_TO_SECONDS(info.modify_time);
    const std::optional<std::string> text = read_text(path);
    const std::optional<std::string> report =
        text ? crash_report_text(*text, crashed_at) : std::nullopt;
    if (!report) {
        const bool set_aside = SDL_RenamePath(path.c_str(), (path + corrupt_suffix).c_str());
        SDL_Log("game: the last run crashed, but what it left cannot be read%s",
                set_aside ? " and was set aside" : "");
        return std::nullopt;
    }
    std::string name = fresh_report_name(files, crashed_at);
    if (!files.write(name, *report)) {
        return std::nullopt;
    }
    SDL_RemovePath(path.c_str());
    SDL_Log("game: crash report saved %s (%zu bytes)", name.c_str(), report->size());
    return name;
}

} // namespace cogs::game
