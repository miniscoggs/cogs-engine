#pragma once

#include "cogs/input/input.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cogs {

// One step of an input script, played at the start of frame `frame` (0 is the first frame).
struct InputScriptLine {
    enum class Kind : std::uint8_t {
        Action,  // `frame action`: press and release a key bound to `action`
        Pointer, // `frame pointer x y`: a left click at x, y
    };

    std::uint64_t frame = 0;
    Kind kind = Kind::Action;
    std::string action;
    std::int32_t x = 0; // window pixels from the top left, as PointerEvent
    std::int32_t y = 0;
};

struct InputScript {
    std::vector<InputScriptLine> lines; // by frame, in file order within a frame
    std::string error;                  // empty when the script parsed
};

// One line per step; `#` starts a comment and blank lines are skipped.
InputScript parse_input_script(std::string_view text);

// Appends the SDL events that play `line` on the window `window_id` of `pixel_density`. False,
// with `error` set, when the action is unknown or has no key bound.
bool append_script_events(const InputScriptLine &line, const input::ActionMap &actions,
                          SDL_WindowID window_id, float pixel_density,
                          std::vector<SDL_Event> &events, std::string &error);

} // namespace cogs
