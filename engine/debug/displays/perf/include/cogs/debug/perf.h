#pragma once

#include "cogs/core/game_clock.h"
#include "cogs/debug/debug_host.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace cogs::debug {

// What a game adds to the figures every app has.
struct GameFigures {
    const GameClock &clock;
    bool real_time = false; // false for a turn-based game, whose ticks mean nothing
    std::size_t script_bytes = 0;
    const std::map<std::string, std::uint32_t> &native_calls; // this frame's, by group
    bool held_by_error = false; // who holds the clock's Debug reason
    bool held_by_tools = false;
};

// Asked several times a frame; nothing while there is no game.
using GameFigureSource = std::function<std::optional<GameFigures>()>;

inline constexpr std::string_view perf_window = "perf"; // F1 toggles it until bound anew

// Adds the performance display and the stats fps, frame, draws, memory and ticks, and calls when
// there is a `game`. Without one, ticks are the app's own.
void register_perf(DebugHost &host, GameFigureSource game = {});

} // namespace cogs::debug
