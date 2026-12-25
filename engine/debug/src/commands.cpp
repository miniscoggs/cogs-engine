#include "cogs/debug/commands.h"

#include "cogs/core/app.h"
#include "cogs/input/binding_names.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <utility>

namespace cogs::debug {

namespace {

constexpr std::size_t scrollback_length = 1000;
constexpr std::string_view blanks = " \t\r\n";

struct Word {
    std::string text; // without its quotes
    std::size_t start = 0;
    std::string error; // empty when its quotes are right
};

// The word at or after `position`, which moves past it; none at the end of the line. A word that
// starts with a double quote runs to the next one; \" and \\ inside stand for " and \.
std::optional<Word> next_word(std::string_view line, std::size_t &position) {
    position = std::min(line.find_first_not_of(blanks, position), line.size());
    if (position == line.size()) {
        return std::nullopt;
    }
    Word word;
    word.start = position;
    if (line[position] != '"') {
        position = std::min(line.find_first_of(blanks, position), line.size());
        word.text = line.substr(word.start, position - word.start);
        return word;
    }
    for (++position; position < line.size() && line[position] != '"'; ++position) {
        const std::string_view pair = line.substr(position, 2);
        if (pair == "\\\"" || pair == "\\\\") {
            ++position;
        }
        word.text += line[position];
    }
    if (position == line.size()) {
        word.error = "a quote is not closed";
        return word;
    }
    ++position;
    if (position < line.size() && blanks.find(line[position]) == std::string_view::npos) {
        word.error = "a closing quote needs a space after it";
    }
    return word;
}

std::string_view trimmed(std::string_view text) {
    const std::size_t start = text.find_first_not_of(blanks);
    return start == std::string_view::npos
               ? std::string_view()
               : text.substr(start, text.find_last_not_of(blanks) - start + 1);
}

// Quotes around the whole of it are dropped, so `bind F5 "show perf"` is `bind F5 show perf`.
std::string rest_of_line(std::string_view line, std::size_t position) {
    const std::string_view rest = trimmed(line.substr(position));
    std::size_t end = 0;
    const std::optional<Word> word = next_word(rest, end);
    return word && word->error.empty() && end == rest.size() ? word->text : std::string(rest);
}

std::optional<CommandValue> parse_int(const std::string &text) {
    std::int64_t number = 0;
    const char *end = text.data() + text.size();
    const auto [parsed_to, error] = std::from_chars(text.data(), end, number);
    return error == std::errc() && parsed_to == end ? std::optional<CommandValue>(number)
                                                    : std::nullopt;
}

std::optional<CommandValue> parse_number(const std::string &text) {
    char *end = nullptr; // Apple Clang 14 has no from_chars for a double
    const double number = SDL_strtod(text.c_str(), &end);
    const bool whole = !text.empty() && blanks.find(text.front()) == std::string_view::npos &&
                       end == text.c_str() + text.size();
    return whole && std::isfinite(number) ? std::optional<CommandValue>(number) : std::nullopt;
}

std::optional<CommandValue> parse_bool(const std::string &text) {
    if (text == "on" || text == "true") {
        return true;
    }
    return text == "off" || text == "false" ? std::optional<CommandValue>(false) : std::nullopt;
}

std::optional<CommandValue> parse_choice(const CommandArgument &argument, const std::string &text) {
    const std::vector<std::string> choices = argument.choices(text);
    return std::find(choices.begin(), choices.end(), text) != choices.end()
               ? std::optional<CommandValue>(text)
               : std::nullopt;
}

std::optional<CommandValue> parse_key(const std::string &text) {
    const std::optional<input::BindingSource> key = input::parse_binding(text);
    return key && key->source == input::InputSource::Key
               ? std::optional<CommandValue>(static_cast<std::int64_t>(key->code))
               : std::nullopt;
}

std::optional<CommandValue> parse_value(const CommandArgument &argument, const std::string &text) {
    switch (argument.type) {
    case ArgumentType::Int:
        return parse_int(text);
    case ArgumentType::Number:
        return parse_number(text);
    case ArgumentType::Bool:
        return parse_bool(text);
    case ArgumentType::Choice:
        return parse_choice(argument, text);
    case ArgumentType::Key:
        return parse_key(text);
    case ArgumentType::Text:
    case ArgumentType::Rest:
        break;
    }
    return text;
}

const char *expected(ArgumentType type) {
    switch (type) {
    case ArgumentType::Int:
        return "a whole number";
    case ArgumentType::Number:
        return "a number";
    case ArgumentType::Bool:
        return "on or off";
    case ArgumentType::Choice:
        return "one of its choices";
    case ArgumentType::Key:
        return "a key name";
    case ArgumentType::Text:
    case ArgumentType::Rest:
        break;
    }
    return "text";
}

// The values of the arguments in `line` from `position`; `error` says what is wrong, if anything.
std::vector<CommandValue> parse_arguments(const Command &command, std::string_view line,
                                          std::size_t position, std::string &error) {
    std::vector<CommandValue> values;
    for (const CommandArgument &argument : command.arguments) {
        if (trimmed(line.substr(position)).empty()) {
            if (!argument.optional) {
                error = "<" + argument.name + "> is missing";
            }
            return values;
        }
        if (argument.type == ArgumentType::Rest) {
            values.emplace_back(rest_of_line(line, position));
            return values;
        }
        const Word word = *next_word(line, position);
        if (!word.error.empty()) {
            error = word.error;
            return values;
        }
        std::optional<CommandValue> value = parse_value(argument, word.text);
        if (!value) {
            error = "'" + word.text + "' is not " + expected(argument.type) + " for <" +
                    argument.name + ">";
            return values;
        }
        values.push_back(std::move(*value));
    }
    if (const std::string_view extra = trimmed(line.substr(position)); !extra.empty()) {
        error.assign("unexpected '").append(extra).append("'");
    }
    return values;
}

std::vector<std::string> key_names() {
    std::vector<std::string> names;
    for (int code = SDL_SCANCODE_UNKNOWN + 1; code < SDL_SCANCODE_COUNT; ++code) {
        const char *name = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
        if (SDL_GetScancodeFromName(name) == code) { // some have no name, and some share one
            names.emplace_back(name);
        }
    }
    return names;
}

std::vector<std::string> argument_candidates(const CommandArgument &argument,
                                             std::string_view typed) {
    switch (argument.type) {
    case ArgumentType::Bool:
        return {"on", "off"};
    case ArgumentType::Choice:
        return argument.choices(typed);
    case ArgumentType::Key:
        return key_names();
    default:
        return {};
    }
}

bool starts_with_any_case(const std::string &text, const std::string &prefix) {
    return SDL_strncasecmp(text.c_str(), prefix.c_str(), prefix.size()) == 0;
}

} // namespace

const char *tier_name(Tier tier) { return tier == Tier::Dev ? "dev" : "display"; }

std::string usage(const Command &command) {
    std::string text = command.name;
    for (const CommandArgument &argument : command.arguments) {
        text += argument.optional ? " [" + argument.name + "]" : " <" + argument.name + ">";
    }
    return text;
}

std::string definition_error(const Command &command) {
    if (command.name.empty() || command.name.find_first_of(" \t\r\n\"") != std::string::npos) {
        return "its name is not one word";
    }
    if (!command.run) {
        return "it has nothing to run";
    }
    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        const CommandArgument &argument = command.arguments[index];
        if (argument.type == ArgumentType::Choice && !argument.choices) {
            return "<" + argument.name + "> has no choices";
        }
        if (argument.type == ArgumentType::Rest && index + 1 < command.arguments.size()) {
            return "<" + argument.name + "> takes the rest of the line but is not last";
        }
        if (index > 0 && !argument.optional && command.arguments[index - 1].optional) {
            return "<" + argument.name + "> is required but follows an optional argument";
        }
    }
    return {};
}

bool CommandRegistry::add(Command command) {
    const std::string error = find(command.name) != nullptr ? "there is already one of that name"
                                                            : definition_error(command);
    if (!error.empty()) {
        SDL_Log("cogs-debug: cannot add the command '%s': %s", command.name.c_str(), error.c_str());
        return false;
    }
    const auto place = std::find_if(commands_.begin(), commands_.end(), [&](const auto &other) {
        return other->name > command.name;
    });
    commands_.insert(place, std::make_unique<const Command>(std::move(command)));
    return true;
}

bool CommandRegistry::remove(std::string_view name) {
    return std::erase_if(commands_, [&](const auto &command) { return command->name == name; }) > 0;
}

const Command *CommandRegistry::find(std::string_view name) const {
    for (const auto &command : commands_) {
        if (command->name == name) {
            return command.get();
        }
    }
    return nullptr;
}

std::vector<const Command *> CommandRegistry::commands() const {
    std::vector<const Command *> all;
    all.reserve(commands_.size());
    for (const auto &command : commands_) {
        all.push_back(command.get());
    }
    return all;
}

bool CommandRegistry::run(std::string_view line) {
    std::size_t position = 0;
    const std::optional<Word> name = next_word(line, position);
    if (!name) {
        return true;
    }
    remember("> " + std::string(trimmed(line)));
    const Command *command = name->error.empty() ? find(name->text) : nullptr;
    if (command == nullptr) {
        print(name->error.empty() ? "there is no command '" + name->text + "'; try list"
                                  : name->error);
        return false;
    }
    std::string error;
    const std::vector<CommandValue> values = parse_arguments(*command, line, position, error);
    if (!error.empty()) {
        print(command->name + ": " + error);
        print("usage: " + usage(*command));
        return false;
    }
    command->run(values, [this](std::string_view text) { print(text); });
    return true;
}

Completion CommandRegistry::complete(std::string_view line) const {
    // the words before the one being typed only say which argument it is
    std::size_t position = 0;
    std::size_t words_before = 0;
    const Command *command = nullptr;
    Word typed;
    typed.start = line.size();
    while (const std::optional<Word> word = next_word(line, position)) {
        if (position == line.size()) {
            typed = *word;
            break;
        }
        if (words_before == 0) {
            command = find(word->text);
        }
        ++words_before;
    }
    Completion completion;
    completion.start = typed.start;
    std::vector<std::string> all;
    if (words_before == 0) {
        for (const auto &known : commands_) {
            all.push_back(known->name);
        }
    } else if (command != nullptr && words_before <= command->arguments.size()) {
        all = argument_candidates(command->arguments[words_before - 1], typed.text);
    }
    for (const std::string &candidate : all) {
        if (starts_with_any_case(candidate, typed.text)) {
            completion.candidates.push_back(quote_command_word(candidate));
        }
    }
    return completion;
}

void CommandRegistry::print(std::string_view text) {
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string line(text.substr(start, end - start));
        SDL_Log("cogs-debug: > %s", line.c_str());
        remember(std::move(line));
        start = end + 1;
    }
}

void CommandRegistry::remember(std::string line) {
    scrollback_.push_back(std::move(line));
    if (scrollback_.size() > scrollback_length) {
        scrollback_.pop_front();
    }
}

} // namespace cogs::debug
