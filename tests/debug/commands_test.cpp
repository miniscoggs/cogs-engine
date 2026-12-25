#include "cogs/debug/commands.h"

#include <SDL3/SDL_scancode.h>
#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using cogs::debug::ArgumentType;
using cogs::debug::Command;
using cogs::debug::CommandArgument;
using cogs::debug::CommandOutput;
using cogs::debug::CommandRegistry;
using cogs::debug::CommandValue;
using cogs::debug::Tier;
using Values = std::vector<CommandValue>;
using Lines = std::vector<std::string>;

// all of them, whatever is typed: the registry picks
Lines fruit(std::string_view) { return {"apple", "apricot", "blood orange"}; }

// A registry with one command, `probe`, that records the values it was run with.
struct Probe {
    CommandRegistry registry;
    std::optional<Values> ran;

    explicit Probe(std::vector<CommandArgument> arguments) {
        REQUIRE(registry.add({"probe", "a probe", Tier::Dev, std::move(arguments),
                              [this](const Values &values, const CommandOutput &) {
                                  ran = values;
                              }}));
    }

    // what `line` ran the command with; none when it did not run
    std::optional<Values> run(const std::string &line) {
        ran.reset();
        CHECK(registry.run(line) == ran.has_value());
        return ran;
    }

    Lines printed() const { return {registry.scrollback().begin(), registry.scrollback().end()}; }
};

// `text` read as one argument of a type; none when it was refused
std::optional<CommandValue> read(ArgumentType type, const std::string &text) {
    Probe probe({{"value", type, false, fruit}});
    const std::optional<Values> values = probe.run("probe " + text);
    if (!values) {
        CHECK(probe.printed().back() == "usage: probe <value>");
        return std::nullopt;
    }
    REQUIRE(values->size() == 1);
    return values->front();
}

Lines completed(const CommandRegistry &registry, const std::string &line) {
    return registry.complete(line).candidates;
}

bool ignore(const Command &command) { return CommandRegistry().add(command); }

} // namespace

TEST_CASE("each argument type reads its own values and refuses others") {
    CHECK(read(ArgumentType::Int, "-12") == CommandValue(std::int64_t{-12}));
    CHECK(read(ArgumentType::Int, "9223372036854775807") ==
          CommandValue(std::numeric_limits<std::int64_t>::max()));
    CHECK(read(ArgumentType::Number, "-2.5") == CommandValue(-2.5));
    CHECK(read(ArgumentType::Number, "3") == CommandValue(3.0));
    CHECK(read(ArgumentType::Bool, "on") == CommandValue(true));
    CHECK(read(ArgumentType::Bool, "true") == CommandValue(true));
    CHECK(read(ArgumentType::Bool, "off") == CommandValue(false));
    CHECK(read(ArgumentType::Bool, "false") == CommandValue(false));
    CHECK(read(ArgumentType::Text, "word") == CommandValue(std::string("word")));
    CHECK(read(ArgumentType::Choice, "apricot") == CommandValue(std::string("apricot")));
    CHECK(read(ArgumentType::Choice, "\"blood orange\"") ==
          CommandValue(std::string("blood orange")));
    CHECK(read(ArgumentType::Key, "f5") == CommandValue(std::int64_t{SDL_SCANCODE_F5}));
    CHECK(read(ArgumentType::Key, "\"Left Shift\"") ==
          CommandValue(std::int64_t{SDL_SCANCODE_LSHIFT}));

    for (const char *text : {"1.5", "12x", "x", "\"\"", "9223372036854775808"}) {
        CAPTURE(text);
        CHECK_FALSE(read(ArgumentType::Int, text));
    }
    for (const char *text : {"fast", "1.5x", "\"\"", "\" 1\"", "nan", "inf", "1e999"}) {
        CAPTURE(text);
        CHECK_FALSE(read(ArgumentType::Number, text));
    }
    CHECK_FALSE(read(ArgumentType::Bool, "maybe"));
    CHECK_FALSE(read(ArgumentType::Choice, "pear"));
    CHECK_FALSE(read(ArgumentType::Key, "Nonsense"));
    CHECK_FALSE(read(ArgumentType::Key, "mouse:left"));
}

TEST_CASE("text may be quoted, with quotes and backslashes in it") {
    CHECK(read(ArgumentType::Text, "\"two  words\"") == CommandValue(std::string("two  words")));
    CHECK(read(ArgumentType::Text, "\"\"") == CommandValue(std::string()));
    const std::string typed = R"("say \"hi\" \\ C:\new")"; // MSVC misreads raw strings in CHECK
    const std::string meant = R"(say "hi" \ C:\new)";
    CHECK(read(ArgumentType::Text, typed) == CommandValue(meant));
    CHECK_FALSE(read(ArgumentType::Text, "\"open"));
    CHECK_FALSE(read(ArgumentType::Text, "\"stuck\"on"));
}

TEST_CASE("rest is what is left of the line, as typed") {
    Probe probe({{"key", ArgumentType::Key}, {"line", ArgumentType::Rest}});
    const auto rest = [&probe](const std::string &line) {
        const std::optional<Values> values = probe.run(line);
        REQUIRE(values);
        REQUIRE(values->size() == 2);
        return std::get<std::string>(values->at(1));
    };
    CHECK(rest("probe F5   say  \"a b\" c  ") == "say  \"a b\" c");
    CHECK(rest("probe F5 \"show perf\"") == "show perf");
    CHECK(rest("probe F5 say \"open") == "say \"open");
    CHECK_FALSE(probe.run("probe F5"));
}

TEST_CASE("a bad line says what is wrong and the usage, and runs nothing") {
    Probe probe({{"count", ArgumentType::Int}, {"on|off", ArgumentType::Bool, true}});
    const auto complaint = [&probe](const std::string &line) {
        probe.registry.clear_scrollback();
        CHECK_FALSE(probe.run(line));
        const Lines printed = probe.printed();
        REQUIRE(printed.size() == 3); // after the line itself
        CHECK(printed[0] == "> " + line);
        CHECK(printed[2] == "usage: probe <count> [on|off]");
        return printed[1];
    };
    CHECK(complaint("probe") == "probe: <count> is missing");
    CHECK(complaint("probe many") == "probe: 'many' is not a whole number for <count>");
    CHECK(complaint("probe 1 maybe") == "probe: 'maybe' is not on or off for <on|off>");
    CHECK(complaint("probe 1 on again now") == "probe: unexpected 'again now'");
    CHECK(complaint("probe \"1") == "probe: a quote is not closed");
    CHECK(probe.run("probe 1") == Values{std::int64_t{1}});
    CHECK(probe.run("  probe 1 off ") == Values{std::int64_t{1}, false});

    probe.registry.clear_scrollback();
    CHECK_FALSE(probe.run("prob 1"));
    CHECK(probe.printed() == Lines{"> prob 1", "there is no command 'prob'; try list"});
    probe.registry.clear_scrollback();
    CHECK(probe.registry.run("  "));
    CHECK(probe.printed().empty());
}

TEST_CASE("a malformed command or a second of one name is not added") {
    const auto run = [](const Values &, const CommandOutput &) {};
    CHECK_FALSE(ignore({"", "", Tier::Display, {}, run}));
    CHECK_FALSE(ignore({"two words", "", Tier::Display, {}, run}));
    CHECK_FALSE(ignore({"idle", "", Tier::Display, {}, {}}));
    CHECK_FALSE(ignore({"pick", "", Tier::Display, {{"one", ArgumentType::Choice}}, run}));
    CHECK_FALSE(ignore({"say",
                        "",
                        Tier::Display,
                        {{"line", ArgumentType::Rest}, {"after", ArgumentType::Text}},
                        run}));
    CHECK_FALSE(ignore({"say",
                        "",
                        Tier::Display,
                        {{"maybe", ArgumentType::Int, true}, {"must", ArgumentType::Int}},
                        run}));
    CommandRegistry registry;
    CHECK(registry.add({"say", "first", Tier::Display, {}, run}));
    CHECK_FALSE(registry.add({"say", "second", Tier::Display, {}, run}));
    CHECK(registry.find("say")->help == "first");
}

TEST_CASE("the word being typed completes to command names, then to its argument's values") {
    Probe probe({{"fruit", ArgumentType::Choice, false, fruit},
                 {"switch", ArgumentType::Bool},
                 {"key", ArgumentType::Key},
                 {"count", ArgumentType::Int}});
    CommandRegistry &registry = probe.registry;
    const auto run = [](const Values &, const CommandOutput &) {};
    REQUIRE(registry.add({"print", "", Tier::Display, {}, run}));
    REQUIRE(registry.add({"play", "", Tier::Display, {}, run}));

    CHECK(completed(registry, "") == Lines{"play", "print", "probe"});
    CHECK(completed(registry, "pr") == Lines{"print", "probe"});
    CHECK(completed(registry, "x").empty());
    CHECK(registry.complete("  pr").start == 2);

    CHECK(completed(registry, "probe ") == Lines{"apple", "apricot", "\"blood orange\""});
    CHECK(registry.complete("probe ").start == 6);
    CHECK(completed(registry, "probe AP") == Lines{"apple", "apricot"});
    CHECK(registry.complete("probe ap").start == 6);
    CHECK(completed(registry, "probe \"blood o") == Lines{"\"blood orange\""});
    CHECK(registry.complete("probe \"blood o").start == 6);
    CHECK(completed(registry, "probe apple o") == Lines{"on", "off"});
    CHECK(completed(registry, "probe apple on left s") == Lines{}); // `left` alone is the key
    CHECK(completed(registry, "probe apple on \"left s") == Lines{"\"Left Shift\""});
    CHECK(completed(registry, "probe apple on F5 ").empty()); // a number has none
    CHECK(completed(registry, "probe apple on F5 1 ").empty());
    CHECK(completed(registry, "nothing ").empty());
}

TEST_CASE("the choices are asked for each time") {
    Lines levels = {"one"};
    Probe probe({{"level", ArgumentType::Choice, false, [&levels](std::string_view) { return levels; }}});
    CHECK_FALSE(probe.run("probe two"));
    levels.push_back("two");
    CHECK(probe.run("probe two"));
    CHECK(completed(probe.registry, "probe t") == Lines{"two"});
}

TEST_CASE("the choices are asked for with what is typed") {
    Lines typed;
    Probe probe({{"level", ArgumentType::Choice, false, [&typed](std::string_view text) {
                      typed.emplace_back(text);
                      return Lines{"one", "two"};
                  }}});
    CHECK(probe.run("probe one"));
    CHECK(completed(probe.registry, "probe t") == Lines{"two"});
    CHECK(completed(probe.registry, "probe ") == Lines{"one", "two"});
    CHECK(typed == Lines{"one", "t", ""});
}

TEST_CASE("a removed command is gone and its name free") {
    Probe probe({});
    CHECK(probe.registry.remove("probe"));
    CHECK_FALSE(probe.registry.remove("probe"));
    CHECK(probe.registry.find("probe") == nullptr);
    CHECK(probe.registry.add({"probe", "another", Tier::Display, {},
                              [](const Values &, const CommandOutput &) {}}));
}

TEST_CASE("the scrollback keeps the newest lines, split where the text is") {
    CommandRegistry registry;
    registry.print("first\nsecond");
    CHECK(Lines(registry.scrollback().begin(), registry.scrollback().end()) ==
          Lines{"first", "second"});
    for (int line = 0; line < 2000; ++line) {
        registry.print(std::to_string(line));
    }
    CHECK(registry.scrollback().size() == 1000);
    CHECK(registry.scrollback().back() == "1999");
}
