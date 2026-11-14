#include "cogs/core/app.h"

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

} // namespace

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
            command_line.overlay = true;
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
        } else {
            command_line.ignored.emplace_back(argument);
        }
    }
    return command_line;
}

} // namespace cogs
