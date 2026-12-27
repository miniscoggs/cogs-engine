#include "cogs/game/crash_record.h"

#include "cogs/core/log_tail.h"
#include "cogs/game/game_runtime.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

using cogs::game::BlackBox;
using cogs::game::CrashRecord;

namespace {

const std::string folder = std::string(COGS_TEST_STORAGE_DIR) + "/crash_record";
const std::string pending = folder + "/crash.pending";

bool exists(const std::string &path) { return SDL_GetPathInfo(path.c_str(), nullptr); }

std::string read(const std::string &path) {
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    std::string text(static_cast<const char *>(data), data != nullptr ? size : 0);
    SDL_free(data);
    return text;
}

cogs::game::GameSetup boxed_setup() {
    cogs::game::GameSetup setup;
    setup.id = "boxed";
    setup.version = "1.2.0";
    return setup;
}

BlackBox played_box(bool real_time) {
    BlackBox box;
    box.begin("7", 2, real_time);
    box.set_snapshot("{\"x\":\"a\\nb\"}", 5, 0);
    box.add_action("{\"a\":1}", true);
    box.set_ticks(9);
    return box;
}

// Empties the folder but for what a crash of the box's game leaves in it.
void crash(const BlackBox &box, const cogs::LogTail &log_tail) {
    cogs::storage::Storage files(folder);
    for (const std::string &name : files.list("reports")) {
        files.remove(name);
    }
    REQUIRE(SDL_CreateDirectory(folder.c_str()));
    SDL_RemovePath(pending.c_str());
    SDL_RemovePath((pending + ".corrupt").c_str());
    CrashRecord record(box, &log_tail);
    record.prepare(boxed_setup(), "abc");
    const cogs::crash::PathText path = cogs::crash::path_text(pending);
    cogs::crash::File file(path);
    CrashRecord::write(&record, file, "access violation");
}

} // namespace

TEST_CASE("a crash file becomes the report the black box would give, once") {
    bool real_time = true;
    SUBCASE("of a real-time game") {}
    SUBCASE("of a turn-based game") { real_time = false; }
    cogs::LogTail log_tail;
    log_tail.add("one");
    log_tail.add("two\nlines");
    const BlackBox box = played_box(real_time);
    crash(box, log_tail);
    REQUIRE(cogs::game::has_crash_file(folder));
    SDL_PathInfo info{};
    REQUIRE(SDL_GetPathInfo(pending.c_str(), &info));

    cogs::storage::Storage files(folder);
    const std::optional<std::string> name = cogs::game::report_last_crash(files);
    REQUIRE(name);
    CHECK_FALSE(cogs::game::has_crash_file(folder));
    CHECK(files.list("reports") == std::vector<std::string>{*name});
    const cogs::script::ScriptError error{"crash", "access violation", ""};
    const cogs::game::GameSetup setup = boxed_setup();
    const std::vector<std::string> log = log_tail.lines();
    const std::string expected = cogs::game::black_box_report(
        box, {setup, "crash", "abc", &error, log, SDL_NS_TO_SECONDS(info.modify_time)});
    CHECK(files.read(*name) == expected);
}

TEST_CASE("a crash file that cannot be read is set aside with one log line") {
    const cogs::LogTail no_lines;
    crash(played_box(true), no_lines);
    std::string text = read(pending);
    SUBCASE("cut short") { text.resize(text.size() / 2); }
    SUBCASE("without its last line") { text.resize(text.rfind("end 0")); }
    SUBCASE("of a game whose text was damaged") { text[text.find("\"seed\"")] = '}'; }
    SUBCASE("without a part") { text.erase(text.find("ticks 1\n"), 10); }
    SUBCASE("empty") { text.clear(); }
    REQUIRE(SDL_SaveFile(pending.c_str(), text.data(), text.size()));

    cogs::storage::Storage files(folder);
    cogs::LogTail log_tail;
    log_tail.start();
    CHECK_FALSE(cogs::game::report_last_crash(files));
    log_tail.stop();
    CHECK(log_tail.lines().size() == 1);
    CHECK_FALSE(exists(pending));
    CHECK(read(pending + ".corrupt") == text);
    CHECK(files.list("reports").empty());
}

TEST_CASE("a crash with no whole game to report leaves no file") {
    BlackBox box;
    box.begin("7", 2, true);
    crash(box, cogs::LogTail());
    CHECK_FALSE(cogs::game::has_crash_file(folder));
}
