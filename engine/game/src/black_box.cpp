#include "cogs/game/black_box.h"

#include "cogs/core/json_text.h"
#include "cogs/core/version.h"
#include "cogs/game/game_runtime.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_platform.h>
#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <vector>

namespace cogs::game {

namespace {

constexpr char ticks_key[] = ",\"ticks\":";

} // namespace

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
    ticks_length_ = 0;
    if (real_time_) {
        ticks_length_ = static_cast<std::size_t>(
            std::snprintf(ticks_.data(), ticks_.size(), "%s%" PRId64, ticks_key, ticks));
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

std::string_view BlackBox::ticks_text() const {
    constexpr std::size_t key_length = sizeof(ticks_key) - 1;
    return ticks_length_ == 0 ? std::string_view()
                              : std::string_view(ticks_.data(), ticks_length_).substr(key_length);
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

std::string build_text(const GameSetup &setup, std::string_view script_hash) {
    std::string text;
    char separator = '{';
    for (const auto &[name, value] : build_fields(setup, script_hash)) {
        text += separator + json_string(name) + ":" + json_string(value);
        separator = ',';
    }
    return text + "}";
}

// Everything is written as serialisePlain would, fields in byte order included: the checksum is of
// that text, which a reader makes again from the data.
std::string report_text(const ReportText &report) {
    std::string data = "{\"build\":";
    data.append(report.build);
    data.append(",\"devOnly\":").append(report.dev_only ? "true" : "false");
    if (report.error != nullptr) {
        data += ",\"error\":{\"message\":" + json_string(report.error->message) +
                ",\"traceback\":" + json_string(report.error->traceback) +
                ",\"what\":" + json_string(report.error->label) + "}";
    }
    data += ",\"log\":[";
    for (std::size_t index = 0; index < report.log.size(); ++index) {
        data += (index > 0 ? "," : "") + json_string(report.log[index]);
    }
    data += "],\"reason\":" + json_string(report.reason) + ",";
    data.append(report.game);
    data += ",\"stateHash\":" + json_string(storage::checksum(report.state));
    if (!report.ticks.empty()) {
        data.append(",\"tick\":").append(report.ticks);
    }
    data += "}";
    return "{\"header\":{\"checksum\":" + json_string(storage::checksum(data)) +
           ",\"engineVersion\":" + json_string(report.engine_version) +
           ",\"gameId\":" + json_string(report.game_id) +
           ",\"gameVersion\":" + json_string(report.game_version) +
           ",\"kind\":\"report\",\"savedAt\":" + std::to_string(report.saved_at) +
           ",\"schema\":1},\"data\":" + data + "}";
}

std::string black_box_report(const BlackBox &box, const BlackBoxReport &about) {
    const std::string build = build_text(about.setup, about.script_hash);
    std::string game;
    for (std::string_view piece : box.pieces()) {
        game.append(piece);
    }
    ReportText report;
    report.game_id = about.setup.id;
    report.game_version = about.setup.version;
    report.engine_version = version();
    report.build = build;
    report.reason = about.reason;
    report.game = game;
    report.state = box.snapshot_state();
    report.ticks = box.ticks_text();
    report.dev_only = box.dev_only();
    report.error = about.error;
    report.log = about.log;
    report.saved_at = about.saved_at;
    return report_text(report);
}

std::string report_name(std::int64_t seconds, int number) {
    SDL_DateTime time{};
    SDL_TimeToDateTime(SDL_SECONDS_TO_NS(static_cast<SDL_Time>(seconds)), &time, false);
    std::array<char, 64> name{};
    std::snprintf(name.data(), name.size(), "reports/%04d-%02d-%02d-%02d%02d%02d-%d.json",
                  time.year, time.month, time.day, time.hour, time.minute, time.second, number);
    return name.data();
}

std::string fresh_report_name(const storage::Storage &files, std::int64_t seconds) {
    const std::vector<std::string> taken = files.list("reports");
    int number = 1;
    while (std::find(taken.begin(), taken.end(), report_name(seconds, number)) != taken.end()) {
        ++number;
    }
    return report_name(seconds, number);
}

} // namespace cogs::game
