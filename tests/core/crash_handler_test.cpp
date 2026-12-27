#include "cogs/core/crash_handler.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <string>

TEST_CASE("a crash file is made by its first write, over an earlier one") {
    REQUIRE(SDL_CreateDirectory(COGS_TEST_STORAGE_DIR));
    const std::string path = std::string(COGS_TEST_STORAGE_DIR) + "/crash \xC3\xA9.txt"; // any letter
    SDL_RemovePath(path.c_str());
    const cogs::crash::PathText native_path = cogs::crash::path_text(path);
    { cogs::crash::File unwritten(native_path); }
    CHECK_FALSE(SDL_GetPathInfo(path.c_str(), nullptr));
    for (int run = 0; run < 2; ++run) {
        cogs::crash::File file(native_path);
        file.write("a ");
        file.write(std::uint64_t{0});
        file.write(" ");
        file.write(std::numeric_limits<std::uint64_t>::max());
    }
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    REQUIRE(data != nullptr);
    CHECK(std::string(static_cast<const char *>(data), size) == "a 0 18446744073709551615");
    SDL_free(data);
}

TEST_CASE("a crash file that cannot be made is given up quietly") {
    const cogs::crash::PathText path =
        cogs::crash::path_text(std::string(COGS_TEST_STORAGE_DIR) + "/no_such_folder/crash");
    cogs::crash::File file(path);
    file.write("lost");
    file.write("lost too");
}
