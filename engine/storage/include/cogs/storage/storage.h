#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::storage {

// Lower-case letters, digits, '-' and '_', at least one, eg "cog-catcher".
bool valid_game_id(std::string_view id);
// The same followed by ".json", eg "settings.json", in at most one folder named the same way, eg
// "reports/first.json".
bool valid_file_name(std::string_view name);

// Where the player's files for a game go: SDL's per-user folder natively, which this creates, and
// on web a folder the browser keeps (see web/storage_pre.js). Empty, having logged, on failure.
std::string player_folder(std::string_view game_id);

// The FNV-1a 64-bit hash of `text` as 16 hex digits.
std::string checksum(std::string_view text);

// Small text files in one folder and the folders in it, each made by the first write. Beside a file NAME there may be
// NAME.bak, what it held before the last write, and NAME.corrupt, one that was set aside. A NAME
// that is not valid_file_name() fails. Every call finishes before it returns, except that on web
// the browser stores the change a moment later.
class Storage {
  public:
    // Clears away what a write that was cut short left behind.
    explicit Storage(std::string_view folder);

    std::optional<std::string> read(std::string_view name) const; // nothing when there is no file
    std::optional<std::string> read_backup(std::string_view name) const;
    // Replaces the file in one step, so a crash leaves the old text or the new, as the file or its
    // backup. False, having logged, on failure.
    bool write(std::string_view name, std::string_view text);
    // Renames the file to NAME.corrupt, over any earlier one; the next write then keeps the backup.
    bool quarantine(std::string_view name);
    // Deletes the file and its backup, but not one set aside. True when neither is there any more.
    bool remove(std::string_view name);
    // The names of the files in one of its folders, or beside them for "", in byte order. Backups
    // and files set aside are left out.
    std::vector<std::string> list(std::string_view folder) const;
    // Where a file is on disk, whether or not it exists; the suffix is one of those above.
    std::string path(std::string_view name, const char *suffix = "") const;

  private:
    std::string folder_; // ends in a slash
};

} // namespace cogs::storage
