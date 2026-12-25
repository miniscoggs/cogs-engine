#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cogs::debug {

// What a window or a command may do: Display ones only read, Dev ones may change the game.
enum class Tier : std::uint8_t { Display, Dev };

const char *tier_name(Tier tier); // "display" or "dev"

enum class ArgumentType : std::uint8_t {
    Int,    // a whole number: std::int64_t
    Number, // any finite number: double
    Bool,   // on, off, true or false: bool
    Text,   // one word, or several in double quotes: std::string
    Choice, // one of CommandArgument::choices: std::string
    Key,    // a key by name, eg F5 or "Left Shift": its SDL_Scancode as std::int64_t
    Rest,   // what is left of the line, as typed, last only: std::string
};

struct CommandArgument {
    std::string name;
    ArgumentType type = ArgumentType::Text;
    bool optional = false; // only optional ones may follow
    // For Choice, asked each time: at least those that start with the text given, which is all of a
    // word being checked and as much as is typed of one being completed.
    std::function<std::vector<std::string>(std::string_view)> choices = {};
};

using CommandValue = std::variant<std::int64_t, double, bool, std::string>;
using CommandOutput = std::function<void(std::string_view)>; // prints text, one line or several

struct Command {
    std::string name; // unique, one word
    std::string help; // one line
    Tier tier = Tier::Display;
    std::vector<CommandArgument> arguments;
    // One value per argument given, so fewer than `arguments` when optional ones were left out.
    std::function<void(const std::vector<CommandValue> &, const CommandOutput &)> run = {};
};

struct Completion {
    std::size_t start = 0; // where in the line the word being typed begins
    std::vector<std::string> candidates; // to put in its place, quoted where they need it
};

// The commands of a debug build and what they have printed. Lines are parsed against the command's
// arguments, never evaluated.
class CommandRegistry {
  public:
    // False, having logged why, when the name is taken or the command is malformed.
    bool add(Command command);
    bool remove(std::string_view name); // not while it runs; false when there is none
    const Command *find(std::string_view name) const;
    std::vector<const Command *> commands() const; // by name

    // Called by each library that may change the game, so that commands others define can be held
    // to their tier.
    void allow_dev_tier() { dev_tier_allowed_ = true; }
    bool dev_tier_allowed() const { return dev_tier_allowed_; }

    // Runs one line. One that does not parse prints what is wrong and the usage, runs nothing and
    // returns false; a blank one does nothing.
    bool run(std::string_view line);
    // What the last word of `line`, the text up to the cursor, could become.
    Completion complete(std::string_view line) const;

    // To the scrollback, and to the log as `cogs-debug: > <line>`.
    void print(std::string_view text);
    const std::deque<std::string> &scrollback() const { return scrollback_; } // oldest first
    void clear_scrollback() { scrollback_.clear(); }

  private:
    void remember(std::string line);

    // held by pointer, as a command may add another
    std::vector<std::unique_ptr<const Command>> commands_;
    std::deque<std::string> scrollback_;
    bool dev_tier_allowed_ = false;
};

std::string usage(const Command &command); // eg `help [command]`
std::string definition_error(const Command &command); // what is malformed in it; empty when nothing is

} // namespace cogs::debug
