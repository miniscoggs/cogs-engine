#pragma once

#include <SDL3/SDL_log.h>

#include <array>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace cogs {

// The last lines logged through SDL, from any thread, while it is started. Its memory is taken once,
// so keeping a line allocates nothing; what SDL did with the line before still happens.
class LogTail {
  public:
    static constexpr std::size_t line_capacity = 200;
    static constexpr std::size_t line_bytes = 1024; // a longer line is cut, between characters

    LogTail() : lines_(line_capacity) {}
    ~LogTail() { stop(); }
    LogTail(const LogTail &) = delete;
    LogTail &operator=(const LogTail &) = delete;

    void start();
    void stop(); // puts back the log output start() found; nothing when not started

    void add(std::string_view line);
    std::vector<std::string> lines() const; // oldest first
    // The same for a crashed process, whose other threads may hold the lock for good: a line being
    // added at that moment may come out mixed.
    std::size_t unlocked_count() const { return count_; }
    std::string_view unlocked_line(std::size_t index) const;

  private:
    struct Line {
        std::array<char, line_bytes> text;
        std::size_t length = 0;
    };

    static void SDLCALL output(void *user_data, int category, SDL_LogPriority priority,
                               const char *message);

    mutable std::mutex mutex_;
    std::vector<Line> lines_; // a ring
    std::size_t next_ = 0;
    std::size_t count_ = 0;
    bool started_ = false;
    SDL_LogOutputFunction previous_ = nullptr;
    void *previous_data_ = nullptr;
};

} // namespace cogs
