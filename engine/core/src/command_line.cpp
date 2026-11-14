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
            std::string_view path = index + 1 < argc ? argv[index + 1] : "";
            if (path.empty() || path.substr(0, 2) == "--") { // eg `--capture --exit`
                command_line.error = "--capture needs a file name";
                break;
            }
            command_line.capture_path = path;
            ++index;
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
