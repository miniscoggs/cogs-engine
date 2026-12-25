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
// Coordinates are window pixels from the top left, as PointerEvent; names are binding_names.h's.
struct InputScriptLine {
    enum class Kind : std::uint8_t {
        Action,    // `frame action`: press and release a key bound to `action`
        Pointer,   // `frame pointer [down|move|up] x y`: the left button; a click with no word
        Touch,     // `frame touch down|move|up x y`: one finger
        Key,       // `frame key|keydown|keyup NAME`: a key by name, eg `Left Shift`, `Ctrl+Shift+A`
        Text,      // `frame text CHARACTERS`: what typing gives, without the keys
        PadButton, // `frame pad|paddown|padup BUTTON`, on a simulated controller
        PadAxis,   // `frame axis NAME VALUE`: from -1 to 1, held until the next one
        PadRemove, // `frame padremove`: unplug the simulated controller
        Command,   // `frame command LINE`: for App::command()
    };
    enum class Phase : std::uint8_t { Tap, Down, Move, Up }; // Tap is down, then up

    std::uint64_t frame = 0;
    Kind kind = Kind::Action;
    Phase phase = Phase::Tap; // for Pointer, Touch, Key and PadButton
    std::string action;
    std::string command;
    std::string text;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint32_t code = 0; // an SDL_Scancode, SDL_GamepadButton or SDL_GamepadAxis
    float axis_value = 0.0f;
    bool shift = false; // for Key: the left one, pressed before it and released after
    bool ctrl = false;
};

struct InputScript {
    std::vector<InputScriptLine> lines; // by frame, in file order within a frame
    std::string error;                  // empty when the script parsed
};

// One line per step; `#` starts a comment and blank lines are skipped.
InputScript parse_input_script(std::string_view text);

// The window a script plays on.
struct ScriptWindow {
    SDL_WindowID id = 0;
    float width_pixels = 1.0f;
    float height_pixels = 1.0f;
    float pixel_density = 1.0f;
};

// Appends the SDL events that play `line` on `window`; a Command has none. A Text's
// event points into `line`. False, with `error` set, when the action is unknown or has no key
// bound.
bool append_script_events(const InputScriptLine &line, const input::ActionMap &actions,
                          const ScriptWindow &window, std::vector<SDL_Event> &events,
                          std::string &error);

} // namespace cogs
