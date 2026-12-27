#pragma once

#include "cogs/script/script_host.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace cogs::game {

struct GameSetup;

// The engine's own copy of the running game, for when the script can no longer be asked: what
// GameHost.toReplay() would return and the host's last snapshot, kept as the plain-data text the
// script gives. The text is always ready, in pieces, so that it can be written without building
// anything.
class BlackBox {
  public:
    // Forgets the game it held; the actions, ticks and snapshot of the new one follow.
    void begin(std::string_view seed, std::int64_t state_version, bool real_time);
    void add_action(std::string_view entry, bool dev_only);
    void set_ticks(std::int64_t ticks);
    void set_snapshot(std::string_view state, std::int64_t ticks, std::int64_t log_length);

    // Whether it holds a whole game: a snapshot comes last, so one half given is not used.
    bool complete() const { return !snapshot_.empty(); }
    // One after the other, the `replay` and `snapshot` fields of a report's data.
    std::array<std::string_view, 7> pieces() const;
    std::string_view snapshot_state() const;
    std::int64_t ticks() const { return tick_count_; }
    bool real_time() const { return real_time_; }
    bool dev_only() const { return dev_only_; }

  private:
    std::string actions_;  // the log's entries, with commas between
    std::string identity_; // the fields of the seed and the state version
    std::array<char, 40> ticks_{}; // the field of the ticks; empty for a turn-based game
    std::size_t ticks_length_ = 0;
    std::string snapshot_;
    std::size_t state_begin_ = 0; // the state's text in snapshot_
    std::size_t state_length_ = 0;
    std::int64_t tick_count_ = 0;
    bool real_time_ = false;
    bool dev_only_ = false;
};

// What a report says besides the game itself.
struct BlackBoxReport {
    const GameSetup &setup;
    std::string_view reason;
    std::string_view script_hash;
    const script::ScriptError *error = nullptr; // what it is about, if anything
    std::span<const std::string> log;           // oldest first
    std::int64_t saved_at = 0;                  // seconds since 1970, UTC
};

// The build a game runs in, by the names a report gives its parts, in byte order.
std::array<std::pair<const char *, std::string>, 5> build_fields(const GameSetup &setup,
                                                                 std::string_view script_hash);

// The text of a report file of the game in a complete box, as packages/engine/src/app/report.ts reads
// it: its state hash is of the snapshot, the last state known.
std::string black_box_report(const BlackBox &box, const BlackBoxReport &about);

// "reports/<UTC date and time>-<number>.json", as report.ts names them.
std::string report_name(std::int64_t seconds, int number);

} // namespace cogs::game
