#include "cogs/core/log_tail.h"

#include <algorithm>

namespace cogs {

namespace {

// whether a byte carries on a UTF-8 character begun before it
bool continues_character(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; }

} // namespace

void LogTail::start() {
    if (started_) {
        return;
    }
    started_ = true;
    SDL_GetLogOutputFunction(&previous_, &previous_data_);
    SDL_SetLogOutputFunction(output, this);
}

void LogTail::stop() {
    if (started_) {
        started_ = false;
        SDL_SetLogOutputFunction(previous_, previous_data_);
    }
}

void LogTail::add(std::string_view line) {
    std::size_t length = std::min(line.size(), line_bytes);
    while (length < line.size() && length > 0 && continues_character(line[length])) {
        --length;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    Line &kept = lines_[next_];
    std::copy_n(line.data(), length, kept.text.data());
    kept.length = length;
    next_ = (next_ + 1) % line_capacity;
    count_ = std::min(count_ + 1, line_capacity);
}

std::vector<std::string> LogTail::lines() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> result;
    result.reserve(count_);
    for (std::size_t index = 0; index < count_; ++index) {
        result.emplace_back(unlocked_line(index));
    }
    return result;
}

std::string_view LogTail::unlocked_line(std::size_t index) const {
    const Line &line = lines_[(next_ + line_capacity - count_ + index) % line_capacity];
    return {line.text.data(), line.length};
}

void SDLCALL LogTail::output(void *user_data, int category, SDL_LogPriority priority,
                             const char *message) {
    auto &tail = *static_cast<LogTail *>(user_data);
    tail.add(message);
    if (tail.previous_ != nullptr) {
        tail.previous_(tail.previous_data_, category, priority, message);
    }
}

} // namespace cogs
