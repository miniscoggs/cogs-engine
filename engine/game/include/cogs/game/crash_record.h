#pragma once

#include "cogs/core/crash_handler.h"
#include "cogs/core/log_tail.h"
#include "cogs/game/black_box.h"

#include <optional>
#include <string>
#include <string_view>

namespace cogs::storage {
class Storage;
}

namespace cogs::game {

// Has a crash of this process leave the game in the black box, and the last lines logged, in a file
// in the game's storage folder, which the next run makes a report of. A crash with no game in the
// box leaves none. In builds without the crash handler nothing is ever written.
class CrashRecord {
  public:
    CrashRecord(const BlackBox &box, const LogTail *log_tail) : box_(box), log_tail_(log_tail) {}
    ~CrashRecord() { crash::clear_target(this); }
    CrashRecord(const CrashRecord &) = delete;
    CrashRecord &operator=(const CrashRecord &) = delete;

    // From now on a crash leaves the file in this folder.
    void start(const GameSetup &setup, std::string_view script_hash, const std::string &folder);
    // Its first part: all of the file but what changes as the game runs.
    void prepare(const GameSetup &setup, std::string_view script_hash);

    // The crash::Writer; `context` is a CrashRecord.
    static void write(const void *context, crash::File &file, std::string_view what);

  private:
    const BlackBox &box_;
    const LogTail *log_tail_; // may be null
    std::string build_sections_;
};

bool has_crash_file(const std::string &folder);

// Turns the file a crash left into a report with the reason `crash`, logs its storage name and
// returns it. A file that cannot be read is set aside, and one whose report cannot be written is kept
// for the next run; either is logged.
std::optional<std::string> report_last_crash(storage::Storage &files);

} // namespace cogs::game
