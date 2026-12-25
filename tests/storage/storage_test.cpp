#include "cogs/storage/storage.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

using cogs::storage::Storage;

namespace {

// An empty folder of its own for one test, not yet made.
std::string fresh_folder(const char *name) {
    std::string folder = std::string(COGS_TEST_STORAGE_DIR) + "/" + name + "/";
    int count = 0;
    char **files = SDL_GlobDirectory(folder.c_str(), nullptr, 0, &count);
    for (int index = count - 1; index >= 0; --index) { // a folder comes before what it holds
        SDL_RemovePath((folder + files[index]).c_str());
    }
    SDL_free(files);
    SDL_RemovePath(folder.c_str());
    return folder;
}

bool exists(const std::string &path) { return SDL_GetPathInfo(path.c_str(), nullptr); }

} // namespace

TEST_CASE("a file reads back as it was written, in a folder the write makes") {
    const std::string folder = fresh_folder("round_trip");
    Storage storage(folder);
    CHECK(storage.read("settings.json") == std::nullopt);
    CHECK_FALSE(exists(folder));
    const std::string text("{\"a\":\"\xC3\xA9\r\n\0\"}", 13); // bytes, not lines or C strings
    REQUIRE(storage.write("settings.json", text));
    CHECK(storage.read("settings.json") == text);
    CHECK(storage.read_backup("settings.json") == std::nullopt);
    CHECK(Storage(folder).read("settings.json") == text);
    REQUIRE(storage.write("empty.json", ""));
    CHECK(storage.read("empty.json") == "");
}

TEST_CASE("a folder works with or without its last slash") {
    std::string folder = fresh_folder("slash");
    REQUIRE(Storage(folder).write("a.json", "1"));
    folder.pop_back();
    CHECK(Storage(folder).read("a.json") == "1");
}

TEST_CASE("each write replaces the file and keeps the one before as its backup") {
    const std::string folder = fresh_folder("rotation");
    Storage storage(folder);
    for (const char *text : {"one, the longest", "two", "three"}) {
        REQUIRE(storage.write("slot-1.json", text));
    }
    CHECK(storage.read("slot-1.json") == "three");
    CHECK(storage.read_backup("slot-1.json") == "two");
    CHECK_FALSE(exists(folder + "slot-1.json.tmp"));
}

TEST_CASE("what a write cut short left behind is ignored and cleared away") {
    const std::string folder = fresh_folder("interrupted");
    REQUIRE(Storage(folder).write("slot.json", "whole"));
    const std::string leftover = folder + "slot.json.tmp";
    REQUIRE(SDL_SaveFile(leftover.c_str(), "ha", 2));
    Storage storage(folder);
    CHECK_FALSE(exists(leftover));
    CHECK(storage.read("slot.json") == "whole");
}

TEST_CASE("a write that cannot finish fails and leaves the file as it was") {
    const std::string folder = fresh_folder("blocked");
    Storage storage(folder);
    REQUIRE(storage.write("slot.json", "old"));
    const std::string blocker = folder + "slot.json.tmp"; // a folder cannot be opened to write
    REQUIRE(SDL_CreateDirectory(blocker.c_str()));
    CHECK_FALSE(storage.write("slot.json", "new"));
    CHECK(storage.read("slot.json") == "old");
}

TEST_CASE("a file set aside is kept, and the next write keeps the backup") {
    const std::string folder = fresh_folder("quarantine");
    Storage storage(folder);
    CHECK_FALSE(storage.quarantine("slot.json")); // nothing to set aside
    REQUIRE(storage.write("slot.json", "good"));
    REQUIRE(storage.write("slot.json", "damaged"));
    REQUIRE(storage.quarantine("slot.json"));
    CHECK(storage.read("slot.json") == std::nullopt);
    CHECK(exists(folder + "slot.json.corrupt"));
    REQUIRE(storage.write("slot.json", "new"));
    CHECK(storage.read_backup("slot.json") == "good");
}

TEST_CASE("removing a file takes its backup too, but not one set aside") {
    const std::string folder = fresh_folder("remove");
    Storage storage(folder);
    for (const char *text : {"one", "two"}) {
        REQUIRE(storage.write("slot.json", text));
    }
    REQUIRE(storage.quarantine("slot.json"));
    REQUIRE(storage.write("slot.json", "three"));
    CHECK(storage.remove("slot.json"));
    CHECK(storage.read("slot.json") == std::nullopt);
    CHECK(storage.read_backup("slot.json") == std::nullopt);
    CHECK(exists(folder + "slot.json.corrupt"));
    CHECK(storage.remove("slot.json")); // already gone
}

TEST_CASE("a file in a folder of its own behaves as one beside it") {
    const std::string folder = fresh_folder("nested");
    Storage storage(folder);
    REQUIRE(storage.write("reports/a.json", "one"));
    REQUIRE(storage.write("reports/a.json", "two"));
    CHECK(storage.read("reports/a.json") == "two");
    CHECK(storage.read_backup("reports/a.json") == "one");
    CHECK(storage.read("a.json") == std::nullopt);
    CHECK(exists(storage.path("reports/a.json")));
    const std::string leftover = folder + "reports/a.json.tmp";
    REQUIRE(SDL_SaveFile(leftover.c_str(), "ha", 2));
    CHECK(Storage(folder).read("reports/a.json") == "two");
    CHECK_FALSE(exists(leftover));
    REQUIRE(storage.quarantine("reports/a.json"));
    CHECK(exists(folder + "reports/a.json.corrupt"));
    CHECK(storage.remove("reports/a.json"));
    CHECK(storage.read_backup("reports/a.json") == std::nullopt);
}

TEST_CASE("a folder's files are listed by name, without backups, other files or other folders") {
    using Names = std::vector<std::string>;
    const std::string folder = fresh_folder("listed");
    Storage storage(folder);
    CHECK(storage.list("") == Names{});
    CHECK(storage.list("reports") == Names{});
    for (const char *name : {"reports/b.json", "reports/a.json", "reports/a.json", "top.json",
                             "other/c.json"}) {
        REQUIRE(storage.write(name, "text"));
    }
    REQUIRE(SDL_SaveFile((folder + "reports/Notes.json").c_str(), "ha", 2)); // not one of its names
    REQUIRE(SDL_CreateDirectory((folder + "reports/folder.json").c_str()));
    CHECK(storage.list("reports") == Names{"reports/a.json", "reports/b.json"});
    CHECK(storage.list("") == Names{"top.json"});
    CHECK(storage.list("..") == Names{});
    CHECK(storage.list("reports/") == Names{});
}

TEST_CASE("only plain lower-case .json names are taken") {
    const std::string folder = fresh_folder("names");
    Storage storage(folder);
    for (const char *name : {"", ".json", "settings", "settings.txt", "Settings.json", "a b.json",
                             "../a.json", "/a.json", "a/.json", "A/b.json", "a/b/c.json", "a\\b.json", "c:a.json", "a.b.json",
                             "a.json.bak", "\xC3\xA9.json"}) {
        CAPTURE(name);
        CHECK_FALSE(cogs::storage::valid_file_name(name));
        CHECK_FALSE(storage.write(name, "text"));
        CHECK(storage.read(name) == std::nullopt);
        CHECK(storage.read_backup(name) == std::nullopt);
        CHECK_FALSE(storage.quarantine(name));
        CHECK_FALSE(storage.remove(name));
    }
    CHECK_FALSE(exists(folder));
    CHECK(cogs::storage::valid_file_name("slot_1-a.json"));
    CHECK(cogs::storage::valid_file_name("reports/slot_1-a.json"));
    CHECK(cogs::storage::valid_game_id("cog-catcher"));
    CHECK_FALSE(cogs::storage::valid_game_id("Cog Catcher"));
    CHECK_FALSE(cogs::storage::valid_game_id(""));
}

TEST_CASE("a checksum is the FNV-1a 64-bit hash in 16 hex digits") {
    CHECK(cogs::storage::checksum("") == "cbf29ce484222325");
    CHECK(cogs::storage::checksum("a") == "af63dc4c8601ec8c");
    CHECK(cogs::storage::checksum("foobar") == "85944171f73967e8");
}
