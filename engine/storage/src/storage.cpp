#include "cogs/storage/storage.h"

#include "cogs/core/asset_id.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <utility>

#ifdef __EMSCRIPTEN__
#include <emscripten/em_js.h>

// clang-format off
EM_JS(void, cogs_storage_persist, (), {
    if (Module["cogsStorage"]) { // only in a page; not under Node
        Module["cogsStorage"].persist();
    }
});
// clang-format on
#endif

namespace cogs::storage {

namespace {

constexpr std::string_view extension = ".json";
constexpr const char *temporary_suffix = ".tmp";
constexpr const char *backup_suffix = ".bak";
constexpr const char *corrupt_suffix = ".corrupt";

// has the browser store what changed; elsewhere the files are already on disk
void persist() {
#ifdef __EMSCRIPTEN__
    cogs_storage_persist();
#endif
}

bool exists(const std::string &path) { return SDL_GetPathInfo(path.c_str(), nullptr); }

void log_failure(const char *action, const std::string &path) {
    SDL_Log("storage: cannot %s %s: %s", action, path.c_str(), SDL_GetError());
}

std::optional<std::string> read_file(const std::string &path) {
    if (!exists(path)) {
        return std::nullopt;
    }
    std::size_t size = 0;
    void *data = SDL_LoadFile(path.c_str(), &size);
    if (data == nullptr) {
        log_failure("read", path);
        return std::nullopt;
    }
    std::string text(static_cast<const char *>(data), size);
    SDL_free(data);
    return text;
}

// What matches in a folder, relative to it; a * in the pattern matches no slash.
std::vector<std::string> matching_paths(const std::string &folder, const char *pattern) {
    int count = 0;
    char **found = SDL_GlobDirectory(folder.c_str(), pattern, 0, &count);
    std::vector<std::string> paths(found, found + (found != nullptr ? count : 0));
    SDL_free(found);
    return paths;
}

// flushed to the device, so the rename that follows cannot reach it first
bool write_file(const std::string &path, std::string_view text) {
    SDL_IOStream *stream = SDL_IOFromFile(path.c_str(), "wb");
    if (stream == nullptr) {
        return false;
    }
    const bool written =
        SDL_WriteIO(stream, text.data(), text.size()) == text.size() && SDL_FlushIO(stream);
    return SDL_CloseIO(stream) && written;
}

} // namespace

bool valid_game_id(std::string_view id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char character) {
        return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') ||
               character == '-' || character == '_';
    });
}

bool valid_file_name(std::string_view name) {
    const std::size_t slash = name.find('/');
    if (slash != std::string_view::npos) {
        if (!valid_game_id(name.substr(0, slash))) {
            return false;
        }
        name.remove_prefix(slash + 1);
    }
    return name.size() > extension.size() &&
           name.substr(name.size() - extension.size()) == extension &&
           valid_game_id(name.substr(0, name.size() - extension.size()));
}

std::string player_folder(std::string_view game_id) {
    const std::string id(game_id);
#ifdef __EMSCRIPTEN__
    // storage_pre.js links /cogs_storage to what the browser keeps; else it is a plain folder
    return "/cogs_storage/" + id + "/";
#else
    char *folder = SDL_GetPrefPath("Cogs", id.c_str());
    if (folder == nullptr) {
        log_failure("make the player's folder for", id);
        return "";
    }
    std::string result = folder;
    SDL_free(folder);
    return result;
#endif
}

std::string checksum(std::string_view text) {
    char digits[17];
    std::snprintf(digits, sizeof(digits), "%016" PRIx64, fnv1a64(text));
    return digits;
}

Storage::Storage(std::string_view folder) : folder_(folder) {
    if (!folder_.empty() && folder_.back() != '/' && folder_.back() != '\\') {
        folder_ += '/';
    }
    for (const char *pattern : {"*.json.tmp", "*/*.json.tmp"}) {
        for (const std::string &leftover : matching_paths(folder_, pattern)) {
            SDL_RemovePath((folder_ + leftover).c_str());
        }
    }
}

std::string Storage::path(std::string_view name, const char *suffix) const {
    return folder_ + std::string(name) + suffix;
}

std::optional<std::string> Storage::read(std::string_view name) const {
    return valid_file_name(name) ? read_file(path(name)) : std::nullopt;
}

std::optional<std::string> Storage::read_backup(std::string_view name) const {
    return valid_file_name(name) ? read_file(path(name, backup_suffix)) : std::nullopt;
}

bool Storage::write(std::string_view name, std::string_view text) {
    if (!valid_file_name(name)) {
        return false;
    }
    const std::string current = path(name);
    const std::string temporary = path(name, temporary_suffix);
    const std::string backup = path(name, backup_suffix);
    const bool replaced =
        SDL_CreateDirectory(current.substr(0, current.find_last_of("/\\")).c_str()) &&
        write_file(temporary, text) &&
        (!exists(current) || SDL_RenamePath(current.c_str(), backup.c_str())) &&
        SDL_RenamePath(temporary.c_str(), current.c_str());
    if (!replaced) {
        log_failure("write", current);
        SDL_RemovePath(temporary.c_str());
    }
    persist();
    return replaced;
}

bool Storage::quarantine(std::string_view name) {
    if (!valid_file_name(name) || !exists(path(name))) {
        return false;
    }
    const bool renamed =
        SDL_RenamePath(path(name).c_str(), path(name, corrupt_suffix).c_str());
    if (!renamed) {
        log_failure("set aside", path(name));
    }
    persist();
    return renamed;
}

bool Storage::remove(std::string_view name) {
    if (!valid_file_name(name)) {
        return false;
    }
    bool removed = true;
    // the backup first: cut short, the file is still whole
    for (const std::string &file : {path(name, backup_suffix), path(name)}) {
        if (exists(file) && !SDL_RemovePath(file.c_str())) {
            log_failure("remove", file);
            removed = false;
        }
    }
    persist();
    return removed;
}

std::vector<std::string> Storage::list(std::string_view folder) const {
    std::string prefix;
    if (!folder.empty()) {
        if (!valid_game_id(folder)) {
            return {};
        }
        prefix = std::string(folder) + "/";
    }
    std::vector<std::string> names;
    for (const std::string &file : matching_paths(folder_ + prefix, "*.json")) {
        std::string name = prefix + file;
        SDL_PathInfo info;
        if (valid_file_name(name) && SDL_GetPathInfo(path(name).c_str(), &info) &&
            info.type == SDL_PATHTYPE_FILE) {
            names.push_back(std::move(name));
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace cogs::storage
