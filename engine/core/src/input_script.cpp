#include "cogs/core/input_script.h"

#include "cogs/input/binding_names.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <span>

namespace cogs {

namespace {

using Kind = InputScriptLine::Kind;
using Phase = InputScriptLine::Phase;

struct Command {
    std::string_view word;
    Kind kind;
    Phase phase = Phase::Tap;
};

// a line whose second word is none of these names an action
constexpr Command commands[] = {
    {"pointer", Kind::Pointer},
    {"touch", Kind::Touch},
    {"key", Kind::Key},
    {"keydown", Kind::Key, Phase::Down},
    {"keyup", Kind::Key, Phase::Up},
    {"text", Kind::Text},
    {"pad", Kind::PadButton},
    {"paddown", Kind::PadButton, Phase::Down},
    {"padup", Kind::PadButton, Phase::Up},
    {"axis", Kind::PadAxis},
    {"padremove", Kind::PadRemove},
    {"command", Kind::Command},
};

constexpr SDL_MouseID scripted_mouse_id =
    1; // any id but SDL's touch and pen ones, which are dropped
constexpr SDL_TouchID scripted_touch_id = 1; // likewise
constexpr SDL_FingerID scripted_finger_id = 1;
constexpr SDL_JoystickID scripted_pad_id = 0x7FFFFFFF; // SDL counts real ones up from 1

std::vector<std::string_view> split_words(std::string_view line) {
    std::vector<std::string_view> words;
    std::size_t position = 0;
    while (position < line.size()) {
        const std::size_t start = line.find_first_not_of(" \t\r", position);
        if (start == std::string_view::npos) {
            break;
        }
        const std::size_t end = std::min(line.find_first_of(" \t\r", start), line.size());
        words.push_back(line.substr(start, end - start));
        position = end;
    }
    return words;
}

template <typename Number> bool parse_number(std::string_view word, Number &number) {
    const char *end = word.data() + word.size();
    auto [parsed_to, error] = std::from_chars(word.data(), end, number);
    return error == std::errc() && parsed_to == end;
}

std::optional<Phase> phase_from_word(std::string_view word) {
    if (word == "down") {
        return Phase::Down;
    }
    if (word == "move") {
        return Phase::Move;
    }
    if (word == "up") {
        return Phase::Up;
    }
    return std::nullopt;
}

// `arguments` are the words after `pointer` or `touch`
bool parse_position(std::span<const std::string_view> arguments, InputScriptLine &line,
                    std::string &error) {
    const std::optional<Phase> phase =
        arguments.empty() ? std::nullopt : phase_from_word(arguments[0]);
    if (phase) {
        line.phase = *phase;
        arguments = arguments.subspan(1);
    } else if (line.kind == Kind::Touch) {
        error = "'touch' needs 'down', 'move' or 'up' after it";
        return false;
    }
    if (arguments.size() != 2 || !parse_number(arguments[0], line.x) ||
        !parse_number(arguments[1], line.y) || line.x < 0 || line.y < 0) {
        error = "a position needs two whole-number pixel coordinates, x then y";
        return false;
    }
    return true;
}

// takes `prefix` off the front of `name`, setting `taken` if it was there
bool take_prefix(std::string &name, std::string_view prefix, bool &taken) {
    if (!name.starts_with(prefix)) {
        return false;
    }
    name.erase(0, prefix.size());
    taken = true;
    return true;
}

bool parse_key_name(std::span<const std::string_view> arguments, InputScriptLine &line,
                    std::string &error) {
    std::string name; // may have spaces, eg `Left Shift`
    for (std::string_view word : arguments) {
        name.append(name.empty() ? "" : " ").append(word);
    }
    for (bool found = true; found;) {
        found = take_prefix(name, "Shift+", line.shift) || take_prefix(name, "Ctrl+", line.ctrl);
    }
    const std::optional<input::BindingSource> key = input::parse_binding(name);
    if (!key || key->source != input::InputSource::Key) {
        error = "'" + name + "' is not a key name";
        return false;
    }
    line.code = key->code;
    return true;
}

bool parse_pad_button(std::span<const std::string_view> arguments, InputScriptLine &line,
                      std::string &error) {
    const std::optional<SDL_GamepadButton> button =
        arguments.size() == 1 ? input::gamepad_button_from_name(arguments[0]) : std::nullopt;
    if (!button) {
        error = "a controller button needs one name, eg 'south' or 'dpad_up'";
        return false;
    }
    line.code = static_cast<std::uint32_t>(*button);
    return true;
}

bool parse_pad_axis(std::span<const std::string_view> arguments, InputScriptLine &line,
                    std::string &error) {
    const std::optional<SDL_GamepadAxis> axis =
        arguments.size() == 2 ? input::gamepad_axis_from_name(arguments[0]) : std::nullopt;
    if (axis) {
        const std::string text(arguments[1]);
        char *parsed_to = nullptr;
        const double value = SDL_strtod(text.c_str(), &parsed_to);
        if (parsed_to == text.c_str() + text.size() && value >= -1.0 && value <= 1.0) {
            line.code = static_cast<std::uint32_t>(*axis);
            line.axis_value = static_cast<float>(value);
            return true;
        }
    }
    error = "'axis' needs a name, eg 'left_x', and a value from -1 to 1";
    return false;
}

bool parse_rest(std::span<const std::string_view> arguments, std::string &rest,
                std::string &error) {
    if (arguments.empty()) {
        error = "'command' and 'text' need something after them";
        return false;
    }
    // as typed, spaces included: the words are views of the one line
    const char *end = arguments.back().data() + arguments.back().size();
    rest.assign(arguments.front().data(), end);
    return true;
}

// false, with `error` naming what is wrong, for a line that is not a step
bool parse_line(std::span<const std::string_view> words, InputScriptLine &line,
                std::string &error) {
    if (!parse_number(words[0], line.frame)) {
        error.assign("the frame '").append(words[0]).append("' is not a whole number");
        return false;
    }
    if (words.size() < 2) {
        error = "a frame needs an action or a command, eg 'pointer x y', after it";
        return false;
    }
    std::span<const std::string_view> arguments = words.subspan(2);
    for (const Command &command : commands) {
        if (command.word == words[1]) {
            line.kind = command.kind;
            line.phase = command.phase;
        }
    }
    switch (line.kind) {
    case Kind::Pointer:
    case Kind::Touch:
        return parse_position(arguments, line, error);
    case Kind::Key:
        return parse_key_name(arguments, line, error);
    case Kind::PadButton:
        return parse_pad_button(arguments, line, error);
    case Kind::PadAxis:
        return parse_pad_axis(arguments, line, error);
    case Kind::Command:
        return parse_rest(arguments, line.command, error);
    case Kind::Text:
        return parse_rest(arguments, line.text, error);
    case Kind::Action:
        line.action = words[1];
        break;
    case Kind::PadRemove:
        break;
    }
    if (!arguments.empty()) {
        error.assign("unexpected '").append(arguments[0]).append("'");
        return false;
    }
    return true;
}

SDL_Scancode bound_key(const input::ActionMap &actions, input::ActionId action) {
    for (const input::ActionMap::Entry &binding : actions.bindings()) {
        if (binding.action == action && binding.source == input::InputSource::Key) {
            return static_cast<SDL_Scancode>(binding.code);
        }
    }
    return SDL_SCANCODE_UNKNOWN;
}

void append_key(SDL_Scancode scancode, bool down, SDL_Keymod modifiers, const ScriptWindow &window,
                std::vector<SDL_Event> &events) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.windowID = window.id;
    event.key.scancode = scancode;
    event.key.key = SDL_GetKeyFromScancode(scancode, modifiers, true);
    event.key.mod = modifiers;
    event.key.down = down;
    events.push_back(event);
}

// the key of a Key line, its modifiers going down before it and up after it as a player's would
void append_modified_key(const InputScriptLine &line, bool down, const ScriptWindow &window,
                         std::vector<SDL_Event> &events) {
    const SDL_Keymod shift = line.shift ? SDL_KMOD_LSHIFT : SDL_KMOD_NONE;
    const SDL_Keymod both = shift | (line.ctrl ? SDL_KMOD_LCTRL : SDL_KMOD_NONE);
    const auto key = static_cast<SDL_Scancode>(line.code);
    if (!down) {
        append_key(key, false, both, window, events);
    }
    // an event's modifiers include its own key's going down but not coming up
    if (line.shift && down) {
        append_key(SDL_SCANCODE_LSHIFT, true, shift, window, events);
    }
    if (line.ctrl) {
        append_key(SDL_SCANCODE_LCTRL, down, down ? both : shift, window, events);
    }
    if (line.shift && !down) {
        append_key(SDL_SCANCODE_LSHIFT, false, SDL_KMOD_NONE, window, events);
    }
    if (down) {
        append_key(key, true, both, window, events);
    }
}

void append_pad_button(std::uint32_t button, bool down, std::vector<SDL_Event> &events) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    event.gbutton.which = scripted_pad_id;
    event.gbutton.button = static_cast<Uint8>(button);
    event.gbutton.down = down;
    events.push_back(event);
}

// SDL's mouse events are in window coordinates
void append_mouse_motion(const InputScriptLine &line, const ScriptWindow &window,
                         std::vector<SDL_Event> &events) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = window.id;
    event.motion.which = scripted_mouse_id;
    event.motion.x = static_cast<float>(line.x) / window.pixel_density;
    event.motion.y = static_cast<float>(line.y) / window.pixel_density;
    events.push_back(event);
}

void append_mouse_button(const InputScriptLine &line, bool down, const ScriptWindow &window,
                         std::vector<SDL_Event> &events) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.windowID = window.id;
    event.button.which = scripted_mouse_id;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = down;
    event.button.clicks = 1;
    event.button.x = static_cast<float>(line.x) / window.pixel_density;
    event.button.y = static_cast<float>(line.y) / window.pixel_density;
    events.push_back(event);
}

// SDL's touch events are normalised to the window
void append_finger(const InputScriptLine &line, const ScriptWindow &window,
                   std::vector<SDL_Event> &events) {
    SDL_Event event{};
    event.type = line.phase == Phase::Down   ? SDL_EVENT_FINGER_DOWN
                 : line.phase == Phase::Move ? SDL_EVENT_FINGER_MOTION
                                             : SDL_EVENT_FINGER_UP;
    event.tfinger.windowID = window.id;
    event.tfinger.touchID = scripted_touch_id;
    event.tfinger.fingerID = scripted_finger_id;
    event.tfinger.x = static_cast<float>(line.x) / window.width_pixels;
    event.tfinger.y = static_cast<float>(line.y) / window.height_pixels;
    event.tfinger.pressure = line.phase == Phase::Up ? 0.0f : 1.0f;
    events.push_back(event);
}

// calls press(true), press(false) or both, as the phase says
template <typename Press> void play_presses(Phase phase, const Press &press) {
    if (phase == Phase::Down || phase == Phase::Tap) {
        press(true);
    }
    if (phase == Phase::Up || phase == Phase::Tap) {
        press(false);
    }
}

bool append_action(const InputScriptLine &line, const input::ActionMap &actions,
                   const ScriptWindow &window, std::vector<SDL_Event> &events, std::string &error) {
    const input::ActionId action = actions.find(line.action);
    if (action == input::no_action) {
        error = "unknown action '" + line.action + "'";
        return false;
    }
    const SDL_Scancode key = bound_key(actions, action);
    if (key == SDL_SCANCODE_UNKNOWN) {
        error = "action '" + line.action + "' has no key bound to press";
        return false;
    }
    append_key(key, true, SDL_KMOD_NONE, window, events);
    append_key(key, false, SDL_KMOD_NONE, window, events);
    return true;
}

} // namespace

InputScript parse_input_script(std::string_view text) {
    InputScript script;
    std::size_t line_start = 0;
    for (std::size_t line_number = 1; line_start <= text.size(); ++line_number) {
        const std::size_t line_end = std::min(text.find('\n', line_start), text.size());
        std::string_view line = text.substr(line_start, line_end - line_start);
        line_start = line_end + 1;
        line = line.substr(0, line.find('#'));
        const std::vector<std::string_view> words = split_words(line);
        if (words.empty()) {
            continue;
        }
        InputScriptLine step;
        std::string error;
        if (!parse_line(words, step, error)) {
            script.lines.clear();
            script.error = "line " + std::to_string(line_number) + ": " + error;
            return script;
        }
        script.lines.push_back(std::move(step));
    }
    std::stable_sort(script.lines.begin(), script.lines.end(),
                     [](const InputScriptLine &left, const InputScriptLine &right) {
                         return left.frame < right.frame;
                     });
    return script;
}

bool append_script_events(const InputScriptLine &line, const input::ActionMap &actions,
                          const ScriptWindow &window, std::vector<SDL_Event> &events,
                          std::string &error) {
    switch (line.kind) {
    case Kind::Action:
        return append_action(line, actions, window, events, error);
    case Kind::Pointer:
        append_mouse_motion(line, window, events);
        play_presses(line.phase,
                     [&](bool down) { append_mouse_button(line, down, window, events); });
        break;
    case Kind::Touch:
        append_finger(line, window, events);
        break;
    case Kind::Key:
        play_presses(line.phase, [&](bool down) {
            append_modified_key(line, down, window, events);
        });
        break;
    case Kind::Text: {
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = window.id;
        event.text.text = line.text.c_str();
        events.push_back(event);
        break;
    }
    case Kind::PadButton:
        play_presses(line.phase, [&](bool down) { append_pad_button(line.code, down, events); });
        break;
    case Kind::PadAxis: {
        SDL_Event event{};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.which = scripted_pad_id;
        event.gaxis.axis = static_cast<Uint8>(line.code);
        event.gaxis.value =
            static_cast<Sint16>(SDL_lroundf(line.axis_value * SDL_JOYSTICK_AXIS_MAX));
        events.push_back(event);
        break;
    }
    case Kind::Command:
        break;
    case Kind::PadRemove: {
        SDL_Event event{};
        event.type = SDL_EVENT_GAMEPAD_REMOVED;
        event.gdevice.which = scripted_pad_id;
        events.push_back(event);
        break;
    }
    }
    return true;
}

} // namespace cogs
