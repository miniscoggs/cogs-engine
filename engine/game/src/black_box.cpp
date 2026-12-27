#include "cogs/game/black_box.h"

#include "cogs/core/json_text.h"
#include "cogs/core/version.h"
#include "cogs/game/game_runtime.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_platform.h>
#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <cinttypes>
#include <cstdio>

namespace cogs::game {

void BlackBox::begin(std::string_view seed, std::int64_t state_version, bool real_time) {
    snapshot_.clear(); // first, as it says whether the rest is whole
    actions_.clear();
    identity_.assign(",\"seed\":").append(seed);
    identity_.append(",\"stateVersion\":").append(std::to_string(state_version));
    real_time_ = real_time;
    dev_only_ = false;
    set_ticks(0);
}

void BlackBox::add_action(std::string_view entry, bool dev_only) {
    if (!actions_.empty()) {
        actions_ += ',';
    }
    actions_.append(entry);
    dev_only_ = dev_only_ || dev_only;
}

void BlackBox::set_ticks(std::int64_t ticks) {
    tick_count_ = ticks;
    ticks_length_ = 0;
    if (real_time_) {
        ticks_length_ = static_cast<std::size_t>(
            std::snprintf(ticks_.data(), ticks_.size(), ",\"ticks\":%" PRId64, ticks));
    }
}

void BlackBox::set_snapshot(std::string_view state, std::int64_t ticks, std::int64_t log_length) {
    snapshot_.assign("{\"logLength\":").append(std::to_string(log_length)).append(",\"state\":");
    state_begin_ = snapshot_.size();
    state_length_ = state.size();
    snapshot_.append(state);
    if (real_time_) {
        snapshot_.append(",\"tick\":").append(std::to_string(ticks));
    }
    snapshot_ += '}';
}

std::array<std::string_view, 7> BlackBox::pieces() const {
    return {"\"replay\":{\"actions\":[",
            actions_,
            dev_only_ ? "],\"devOnly\":true" : "]",
            identity_,
            {ticks_.data(), ticks_length_},
            "},\"snapshot\":",
            snapshot_};
}

std::string_view BlackBox::snapshot_state() const {
    return std::string_view(snapshot_).substr(state_begin_, state_length_);
}

std::array<std::pair<const char *, std::string>, 5> build_fields(const GameSetup &setup,
                                                                 std::string_view script_hash) {
    return {{
        {"configuration", COGS_CONFIGURATION},
        {"engineVersion", version()},
        {"gameVersion", setup.version},
        {"platform", SDL_GetPlatform()},
        {"scriptHash", std::string(script_hash)},
    }};
}

// Everything is written as serialisePlain would, fields in byte order included: the checksum is of
// that text, which a reader makes again from the data.
std::string black_box_report(const BlackBox &box, const BlackBoxReport &about) {
    std::string data = "{\"build\":";
    char separator = '{';
    for (const auto &[name, value] : build_fields(about.setup, about.script_hash)) {
        data += separator + json_string(name) + ":" + json_string(value);
        separator = ',';
    }
    data.append("},\"devOnly\":").append(box.dev_only() ? "true" : "false");
    if (about.error != nullptr) {
        data += ",\"error\":{\"message\":" + json_string(about.error->message) +
                ",\"traceback\":" + json_string(about.error->traceback) +
                ",\"what\":" + json_string(about.error->label) + "}";
    }
    data += ",\"log\":[";
    for (std::size_t index = 0; index < about.log.size(); ++index) {
        data += (index > 0 ? "," : "") + json_string(about.log[index]);
    }
    data += "],\"reason\":" + json_string(about.reason) + ",";
    for (std::string_view piece : box.pieces()) {
        data.append(piece);
    }
    data += ",\"stateHash\":" + json_string(storage::checksum(box.snapshot_state()));
    if (box.real_time()) {
        data += ",\"tick\":" + std::to_string(box.ticks());
    }
    data += "}";
    return "{\"header\":{\"checksum\":" + json_string(storage::checksum(data)) +
           ",\"engineVersion\":" + json_string(version()) +
           ",\"gameId\":" + json_string(about.setup.id) +
           ",\"gameVersion\":" + json_string(about.setup.version) +
           ",\"kind\":\"report\",\"savedAt\":" + std::to_string(about.saved_at) +
           ",\"schema\":1},\"data\":" + data + "}";
}

std::string report_name(std::int64_t seconds, int number) {
    SDL_DateTime time{};
    SDL_TimeToDateTime(SDL_SECONDS_TO_NS(static_cast<SDL_Time>(seconds)), &time, false);
    std::array<char, 64> name{};
    std::snprintf(name.data(), name.size(), "reports/%04d-%02d-%02d-%02d%02d%02d-%d.json",
                  time.year, time.month, time.day, time.hour, time.minute, time.second, number);
    return name.data();
}

} // namespace cogs::game
