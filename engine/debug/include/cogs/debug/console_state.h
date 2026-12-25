#pragma once

#include "cogs/debug/commands.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_scancode.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::debug {

// What the console keeps between runs, in console.json once it has a folder: the lines typed and
// the keys bound to lines. Every change is written at once.
class ConsoleState {
  public:
    ConsoleState(); // with F1 bound to the performance display

    // Reads what the folder holds, in place of what is here, and keeps later changes there. A
    // damaged file is set aside. An empty name keeps everything in memory.
    void use_storage(std::string_view folder);

    void remember(std::string_view line); // but not the same line twice running
    const std::vector<std::string> &history() const { return history_; } // oldest first
    // Walks the history: what the input line becomes in place of `typed`, which newer() ends on.
    // Nothing past either end.
    std::optional<std::string> older(std::string_view typed);
    std::optional<std::string> newer();

    // False for the grave key, which is the console's.
    bool bind(SDL_Scancode key, std::string_view line);
    bool unbind(SDL_Scancode key);                   // false when it was not bound
    const std::string *bound(SDL_Scancode key) const; // null when it is not bound
    const std::map<SDL_Scancode, std::string> &binds() const { return binds_; }

  private:
    std::string to_json() const;
    bool from_json(std::string_view text);
    void save();

    std::optional<storage::Storage> storage_;
    std::vector<std::string> history_;
    std::size_t browsed_ = 0; // which line older() gave last; history_.size() for none
    std::string typed_;       // the input line from before the walk
    std::map<SDL_Scancode, std::string> binds_;
};

// Tab in the input line: puts in the first candidate for the word before the cursor, then, while
// the line is left as it was, each of the others in turn.
class LineCompleter {
  public:
    struct Result {
        std::string line;
        std::size_t cursor = 0;
    };

    // Nothing when the word cannot be completed.
    std::optional<Result> next(const CommandRegistry &commands, std::string_view line,
                               std::size_t cursor);
    void line_is(std::string_view line); // forgets the candidates once the line has changed

    const std::vector<std::string> &candidates() const { return candidates_; }
    std::size_t selected() const { return selected_; }

  private:
    std::vector<std::string> candidates_;
    std::size_t selected_ = 0;
    std::string before_; // the line on either side of the candidate
    std::string after_;
    Result result_;
};

} // namespace cogs::debug
