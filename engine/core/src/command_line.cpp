#include "cogs/core/app.h"

#include <SDL3/SDL_stdinc.h>

#include <charconv>
#include <string_view>

namespace cogs {

namespace {

bool parse_frame_count(std::string_view text, std::uint64_t &frames) {
    const char *end = text.data() + text.size();
    auto [parsed_to, error] = std::from_chars(text.data(), end, frames);
    return error == std::errc() && parsed_to == end && frames > 0;
}

// a flag's value is the next argument, which must be there and not be another flag
bool take_value(int argc, const char *const *argv, int &index, std::string &value,
                CommandLine &command_line) {
    std::string_view flag = argv[index];
    std::string_view next = index + 1 < argc ? argv[index + 1] : "";
    if (next.empty() || next.substr(0, 2) == "--") { // eg `--capture --exit`
        command_line.error.assign(flag).append(" needs a value");
        return false;
    }
    value = next;
    ++index;
    return true;
}

// all of `text` as a whole number above 0
bool parse_length(std::string_view text, int &length) {
    const char *end = text.data() + text.size();
    auto [parsed_to, error] = std::from_chars(text.data(), end, length);
    return error == std::errc() && parsed_to == end && length > 0;
}

bool parse_size(std::string_view text, int &width, int &height) {
    std::size_t separator = text.find('x');
    return separator != std::string_view::npos && parse_length(text.substr(0, separator), width) &&
           parse_length(text.substr(separator + 1), height);
}

// all of `text` as a finite number, 0 or above
bool parse_number(const std::string &text, float &number) {
    char *end = nullptr; // Apple Clang 14 has no from_chars for a float
    number = static_cast<float>(SDL_strtod(text.c_str(), &end));
    return !text.empty() && *end == '\0' && number >= 0.0f && SDL_isinff(number) == 0;
}

bool parse_insets(const std::string &text, std::array<float, 4> &insets) {
    std::size_t start = 0;
    for (std::size_t index = 0; index < insets.size(); ++index) {
        bool last = index + 1 == insets.size();
        std::size_t end = last ? text.size() : text.find(',', start);
        if (end == std::string::npos ||
            !parse_number(text.substr(start, end - start), insets[index])) {
            return false;
        }
        start = end + 1;
    }
    return true;
}

// The command begun by the `+` argument at `index`, which moves to its last argument.
std::string take_command(int argc, const char *const *argv, int &index) {
    std::string command = argv[index] + 1;
    for (; index + 1 < argc; ++index) {
        const std::string_view next = argv[index + 1];
        if (next.starts_with("+") || next.starts_with("--")) {
            break;
        }
        // the shell took off any quotes
        command.append(command.empty() ? "" : " ").append(quote_command_word(next));
    }
    return command;
}

} // namespace

std::string quote_command_word(std::string_view word) {
    if (!word.empty() && word.find_first_of(" \t\r\n\"") == std::string_view::npos) {
        return std::string(word);
    }
    std::string quoted = "\"";
    for (const char character : word) {
        if (character == '"' || character == '\\') {
            quoted += '\\';
        }
        quoted += character;
    }
    return quoted + "\"";
}

std::uint64_t CommandLine::exit_after_frames() const {
    if (!exit) {
        return 0;
    }
    return frames > 0 ? frames : 1;
}

CommandLine parse_command_line(int argc, const char *const *argv) {
    CommandLine command_line;
    for (int index = 1; index < argc; ++index) {
        std::string_view argument = argv[index];
        if (argument == "--exit") {
            command_line.exit = true;
        } else if (argument == "--software") {
            command_line.software = true;
        } else if (argument == "--overlay") {
            command_line.startup_commands.emplace_back("show perf");
        } else if (argument == "--debug") {
            command_line.debug = true;
        } else if (argument == "--no-error-pause") {
            command_line.no_error_pause = true;
        } else if (argument == "--resume") {
            command_line.resume = true;
        } else if (argument == "--capture") {
            if (!take_value(argc, argv, index, command_line.capture_path, command_line)) {
                break;
            }
        } else if (argument == "--scene") {
            if (!take_value(argc, argv, index, command_line.scene, command_line)) {
                break;
            }
        } else if (argument == "--simulate") {
            if (!take_value(argc, argv, index, command_line.simulate_path, command_line)) {
                break;
            }
        } else if (argument == "--replay") {
            if (!take_value(argc, argv, index, command_line.replay_path, command_line)) {
                break;
            }
        } else if (argument == "--storage") {
            if (!take_value(argc, argv, index, command_line.storage_dir, command_line)) {
                break;
            }
        } else if (argument == "--size") {
            std::string size;
            if (!take_value(argc, argv, index, size, command_line)) {
                break;
            }
            if (!parse_size(size, command_line.width, command_line.height)) {
                command_line.error = "--size needs a size like 1280x720, got '" + size + "'";
                break;
            }
        } else if (argument == "--display-scale") {
            std::string scale;
            if (!take_value(argc, argv, index, scale, command_line)) {
                break;
            }
            if (!parse_number(scale, command_line.display_scale) ||
                command_line.display_scale == 0.0f) {
                command_line.error = "--display-scale needs a number above 0, got '" + scale + "'";
                break;
            }
        } else if (argument == "--safe-area") {
            std::string insets;
            if (!take_value(argc, argv, index, insets, command_line)) {
                break;
            }
            if (!parse_insets(insets, command_line.safe_area.emplace())) {
                command_line.error =
                    "--safe-area needs insets like 0,44,0,20 (left, top, right, bottom), got '" +
                    insets + "'";
                break;
            }
        } else if (argument == "--frames") {
            if (index + 1 >= argc) {
                command_line.error = "--frames needs a count";
                break;
            }
            std::string_view count = argv[++index];
            if (!parse_frame_count(count, command_line.frames)) {
                command_line.error = "--frames needs a positive whole number, got '";
                command_line.error.append(count).append("'");
                break;
            }
        } else if (argument == "--frame-ms") {
            std::string milliseconds;
            if (!take_value(argc, argv, index, milliseconds, command_line)) {
                break;
            }
            int length = 0;
            if (!parse_length(milliseconds, length)) {
                command_line.error =
                    "--frame-ms needs a positive whole number, got '" + milliseconds + "'";
                break;
            }
            command_line.frame_ms = static_cast<std::uint64_t>(length);
        } else if (argument.starts_with("+")) {
            command_line.startup_commands.push_back(take_command(argc, argv, index));
        } else {
            command_line.ignored.emplace_back(argument);
        }
    }
    return command_line;
}

} // namespace cogs
