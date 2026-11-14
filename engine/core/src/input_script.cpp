#include "cogs/core/input_script.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <charconv>

namespace cogs {

namespace {

constexpr std::string_view pointer_word = "pointer";
constexpr SDL_MouseID scripted_mouse_id =
    1; // any id but SDL's touch and pen ones, which are dropped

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

// false, with `error` naming what is wrong, for a line that is not a step
bool parse_line(const std::vector<std::string_view> &words, InputScriptLine &line,
                std::string &error) {
    if (!parse_number(words[0], line.frame)) {
        error.assign("the frame '").append(words[0]).append("' is not a whole number");
        return false;
    }
    if (words.size() < 2) {
        error = "a frame needs an action or 'pointer x y' after it";
        return false;
    }
    if (words[1] != pointer_word) {
        line.kind = InputScriptLine::Kind::Action;
        line.action = words[1];
        if (words.size() != 2) {
            error.assign("unexpected '").append(words[2]).append("' after the action");
            return false;
        }
        return true;
    }
    line.kind = InputScriptLine::Kind::Pointer;
    if (words.size() != 4 || !parse_number(words[2], line.x) || !parse_number(words[3], line.y) ||
        line.x < 0 || line.y < 0) {
        error = "'pointer' needs two whole-number pixel coordinates, x then y";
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

void append_key_press(SDL_Scancode scancode, SDL_WindowID window_id,
                      std::vector<SDL_Event> &events) {
    for (bool down : {true, false}) {
        SDL_Event event{};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = window_id;
        event.key.scancode = scancode;
        event.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, true);
        event.key.down = down;
        events.push_back(event);
    }
}

void append_click(float x, float y, SDL_WindowID window_id, std::vector<SDL_Event> &events) {
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.windowID = window_id;
    motion.motion.which = scripted_mouse_id;
    motion.motion.x = x;
    motion.motion.y = y;
    events.push_back(motion);
    for (bool down : {true, false}) {
        SDL_Event button{};
        button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        button.button.windowID = window_id;
        button.button.which = scripted_mouse_id;
        button.button.button = SDL_BUTTON_LEFT;
        button.button.down = down;
        button.button.clicks = 1;
        button.button.x = x;
        button.button.y = y;
        events.push_back(button);
    }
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
                          SDL_WindowID window_id, float pixel_density,
                          std::vector<SDL_Event> &events, std::string &error) {
    if (line.kind == InputScriptLine::Kind::Pointer) {
        const float density = pixel_density > 0.0f ? pixel_density : 1.0f;
        append_click(static_cast<float>(line.x) / density, static_cast<float>(line.y) / density,
                     window_id, events); // SDL's mouse events are in window coordinates
        return true;
    }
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
    append_key_press(key, window_id, events);
    return true;
}

} // namespace cogs
