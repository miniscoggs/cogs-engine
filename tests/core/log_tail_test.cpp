#include "cogs/core/log_tail.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <vector>

using cogs::LogTail;

TEST_CASE("the log tail holds the last lines, oldest first") {
    LogTail tail;
    CHECK(tail.lines().empty());
    for (std::size_t line = 0; line < LogTail::line_capacity + 3; ++line) {
        tail.add("line " + std::to_string(line));
    }
    const std::vector<std::string> lines = tail.lines();
    REQUIRE(lines.size() == LogTail::line_capacity);
    CHECK(lines.front() == "line 3");
    CHECK(lines.back() == "line " + std::to_string(LogTail::line_capacity + 2));
}

TEST_CASE("the log tail cuts a long line between characters") {
    LogTail tail;
    const std::string start(LogTail::line_bytes - 1, 'a');
    tail.add(start + "b");
    tail.add(start + "\xc3\xa9"); // two bytes, of which one would fit
    CHECK(tail.lines() == std::vector<std::string>{start + "b", start});
}

TEST_CASE("the log tail takes what SDL logs while started, and passes it on") {
    std::vector<std::string> passed;
    SDL_LogOutputFunction previous = nullptr;
    void *previous_data = nullptr;
    SDL_GetLogOutputFunction(&previous, &previous_data);
    SDL_SetLogOutputFunction(
        [](void *data, int, SDL_LogPriority, const char *message) {
            static_cast<std::vector<std::string> *>(data)->emplace_back(message);
        },
        &passed);
    LogTail tail;
    SDL_Log("before");
    tail.start();
    SDL_Log("during");
    tail.stop();
    SDL_Log("after");
    SDL_SetLogOutputFunction(previous, previous_data);
    CHECK(tail.lines() == std::vector<std::string>{"during"});
    CHECK(passed == std::vector<std::string>{"before", "during", "after"});
}
