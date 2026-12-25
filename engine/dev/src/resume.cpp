#include "cogs/dev/resume.h"

#include "cogs/core/json_text.h"
#include "cogs/core/version.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <json.h>

#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace cogs::dev {

namespace {

constexpr std::string_view file_name = "resume.json";
constexpr std::string_view file_kind = "resume";
constexpr std::string_view file_schema = "1";
// its quotes are not escaped, so it cannot turn up inside the header's strings
constexpr std::string_view data_key = ",\"data\":";

struct FreeJson {
    void operator()(json_value_s *value) const { std::free(value); }
};

struct SavedGame {
    std::uint64_t ticks = 0;
    std::uint64_t play_time_ns = 0;
    double time_scale = 1.0;
    std::string script_hash;
    std::string game; // from GameRuntime::save_state()
};

const json_value_s *member(const json_object_s *object, std::string_view name) {
    const json_object_element_s *element = object != nullptr ? object->start : nullptr;
    while (element != nullptr && name != element->name->string) {
        element = element->next;
    }
    return element != nullptr ? element->value : nullptr;
}

const json_object_s *object_member(const json_object_s *object, std::string_view name) {
    const json_value_s *value = member(object, name);
    return value != nullptr && value->type == json_type_object
               ? static_cast<const json_object_s *>(value->payload)
               : nullptr;
}

// A string's text or a number's digits; empty when there is neither.
std::string text_member(const json_object_s *object, std::string_view name) {
    const json_value_s *value = member(object, name);
    if (value != nullptr && value->type == json_type_string) {
        const auto *text = static_cast<const json_string_s *>(value->payload);
        return {text->string, text->string_size};
    }
    if (value != nullptr && value->type == json_type_number) {
        const auto *number = static_cast<const json_number_s *>(value->payload);
        return {number->number, number->number_size};
    }
    return "";
}

// The part of a file's text its checksum is of.
std::string_view data_text(std::string_view text) {
    const std::size_t key = text.find(data_key);
    return key == std::string_view::npos || text.back() != '}'
               ? std::string_view()
               : text.substr(key + data_key.size(), text.size() - key - data_key.size() - 1);
}

// The game in a file's text, or nothing and `reason` when this game cannot use it.
std::optional<SavedGame> parse_saved(std::string_view text, const game::GameSetup &setup,
                                     std::string &reason) {
    const std::unique_ptr<json_value_s, FreeJson> document(json_parse(text.data(), text.size()));
    const json_object_s *root = document ? json_value_as_object(document.get()) : nullptr;
    const json_object_s *header = object_member(root, "header");
    const json_object_s *data = object_member(root, "data");
    if (header == nullptr || data == nullptr) {
        reason = "resume.json is not readable";
        return std::nullopt;
    }
    if (text_member(header, "kind") != file_kind || text_member(header, "schema") != file_schema) {
        reason = "resume.json is of another kind or schema";
        return std::nullopt;
    }
    if (text_member(header, "checksum") != storage::checksum(data_text(text))) {
        reason = "the checksum of resume.json does not match";
        return std::nullopt;
    }
    const std::string game_id = text_member(header, "gameId");
    if (game_id != setup.id) {
        reason = "resume.json is of the game " + game_id;
        return std::nullopt;
    }
    const std::string state_version = text_member(header, "stateVersion");
    if (state_version != std::to_string(setup.state_version)) {
        reason = "its stateVersion is " + state_version + ", the game's " +
                 std::to_string(setup.state_version);
        return std::nullopt;
    }
    return SavedGame{SDL_strtoull(text_member(data, "ticks").c_str(), nullptr, 10),
                     SDL_strtoull(text_member(data, "playTimeNs").c_str(), nullptr, 10),
                     SDL_strtod(text_member(data, "timeScale").c_str(), nullptr),
                     text_member(header, "scriptHash"), text_member(data, "game")};
}

} // namespace

bool save_resume(game::GameRuntime &runtime) {
    const std::string folder = runtime.storage_folder();
    if (runtime.failed() || !runtime.setup().started || folder.empty()) {
        return false;
    }
    const std::optional<std::string> game = runtime.save_state();
    if (!game) {
        SDL_Log("cogs-dev: resume: the game could not be saved");
        return false;
    }
    const GameClock &clock = runtime.clock();
    std::array<char, 128> clock_fields{};
    SDL_snprintf(clock_fields.data(), clock_fields.size(),
                 "\"ticks\":%" PRIu64 ",\"playTimeNs\":%" PRIu64 ",\"timeScale\":%.17g",
                 clock.tick_count(), clock.play_time_ns(), clock.time_scale());
    const std::string data =
        "{" + std::string(clock_fields.data()) + ",\"game\":" + json_string(*game) + "}";
    const game::GameSetup &setup = runtime.setup();
    std::string text = "{\"header\":{\"kind\":" + json_string(file_kind);
    text.append(",\"schema\":").append(file_schema);
    text += ",\"gameId\":" + json_string(setup.id);
    text += ",\"gameVersion\":" + json_string(setup.version);
    text += ",\"engineVersion\":" + json_string(version());
    text += ",\"stateVersion\":" + std::to_string(setup.state_version);
    text += ",\"scriptHash\":" + json_string(runtime.script_hash());
    text += ",\"checksum\":" + json_string(storage::checksum(data)) + "}";
    text.append(data_key).append(data).append("}");
    return storage::Storage(folder).write(file_name, text);
}

void resume_game(game::GameRuntime &runtime) {
    runtime.carry_state_from([&runtime]() -> std::optional<std::string> {
        const std::string folder = runtime.storage_folder();
        const std::optional<std::string> text =
            folder.empty() ? std::nullopt : storage::Storage(folder).read(file_name);
        std::string reason = "there is no resume.json";
        std::optional<SavedGame> saved =
            text ? parse_saved(*text, runtime.setup(), reason) : std::nullopt;
        if (!saved) {
            SDL_Log("cogs-dev: resume skipped: %s", reason.c_str());
            return std::nullopt;
        }
        runtime.clock().continue_at(saved->ticks, saved->play_time_ns, saved->time_scale);
        SDL_Log("cogs-dev: resumed at tick %" PRIu64 "%s", saved->ticks,
                saved->script_hash != runtime.script_hash() ? ", with a changed script" : "");
        return std::move(saved->game);
    });
}

} // namespace cogs::dev
