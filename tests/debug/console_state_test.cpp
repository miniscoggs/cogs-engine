#include "cogs/debug/console_state.h"

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using cogs::debug::CommandRegistry;
using cogs::debug::ConsoleState;
using cogs::debug::LineCompleter;
using cogs::storage::Storage;
using Lines = std::vector<std::string>;

// A folder for one test, with no console.json in it.
std::string fresh_folder(const char *name) {
    const std::string folder = std::string(COGS_TEST_STORAGE_DIR) + "/console_" + name;
    Storage(folder).remove("console.json");
    return folder;
}

// The line after one more Tab at its end.
std::string tab(LineCompleter &completer, const CommandRegistry &commands,
                const std::string &line) {
    const std::optional<LineCompleter::Result> result =
        completer.next(commands, line, line.size());
    return result ? result->line : "nothing";
}

} // namespace

TEST_CASE("the console's history is walked from the newest line and back to the one being typed") {
    ConsoleState state;
    CHECK(state.older("typed") == std::nullopt);
    CHECK(state.newer() == std::nullopt);
    state.remember("one");
    state.remember("two");
    state.remember("two");
    state.remember("");
    CHECK(state.history() == Lines{"one", "two"});
    CHECK(state.older("typed") == "two");
    CHECK(state.older("two") == "one");
    CHECK(state.older("one") == std::nullopt);
    CHECK(state.newer() == "two");
    CHECK(state.newer() == "typed");
    CHECK(state.newer() == std::nullopt);
    state.older("typed");
    state.remember("three"); // a line run ends the walk
    CHECK(state.older("") == "three");
}

TEST_CASE("the console keeps its last 200 lines") {
    ConsoleState state;
    for (int number = 0; number < 205; ++number) {
        state.remember(std::to_string(number));
    }
    CHECK(state.history().size() == 200);
    CHECK(state.history().front() == "5");
    CHECK(state.history().back() == "204");
}

TEST_CASE("keys are bound to lines, all but the grave key") {
    ConsoleState state;
    REQUIRE(state.bound(SDL_SCANCODE_F1) != nullptr);
    CHECK(*state.bound(SDL_SCANCODE_F1) == "toggle perf");
    CHECK(state.bound(SDL_SCANCODE_F5) == nullptr);
    CHECK(state.bind(SDL_SCANCODE_F5, "version"));
    CHECK(state.bind(SDL_SCANCODE_F5, "help"));
    CHECK(*state.bound(SDL_SCANCODE_F5) == "help");
    CHECK(state.unbind(SDL_SCANCODE_F5));
    CHECK_FALSE(state.unbind(SDL_SCANCODE_F5));
    CHECK_FALSE(state.bind(SDL_SCANCODE_GRAVE, "version"));
    CHECK(state.bound(SDL_SCANCODE_GRAVE) == nullptr);
}

TEST_CASE("history and binds come back from the folder they were kept in") {
    const std::string folder = fresh_folder("kept");
    const std::string awkward = "say \"a\\b\"\t\xC2\xA3"; // quotes, a tab and a pound sign
    {
        ConsoleState state;
        state.use_storage(folder);
        state.remember("one");
        state.remember(awkward);
        state.bind(SDL_SCANCODE_LSHIFT, awkward);
        state.unbind(SDL_SCANCODE_F1);
    }
    ConsoleState state;
    state.remember("before the folder was known");
    state.use_storage(folder);
    CHECK(state.history() == Lines{"one", awkward});
    CHECK(state.older("") == awkward);
    CHECK(state.binds().size() == 1); // F1 stays unbound
    REQUIRE(state.bound(SDL_SCANCODE_LSHIFT) != nullptr);
    CHECK(*state.bound(SDL_SCANCODE_LSHIFT) == awkward);
}

TEST_CASE("a damaged console.json is set aside, and the console starts afresh") {
    const std::string folder = fresh_folder("damaged");
    for (const char *text : {"{\"history\":[", "[]", "{\"history\":[\"one\"]}", "null", ""}) {
        CAPTURE(text);
        REQUIRE(Storage(folder).write("console.json", text));
        ConsoleState state;
        state.use_storage(folder);
        CHECK(state.history().empty());
        CHECK(state.bound(SDL_SCANCODE_F1) != nullptr);
        CHECK(Storage(folder).read("console.json") == std::nullopt);
        state.remember("one");
        CHECK(Storage(folder).read("console.json") != std::nullopt);
    }
    // an entry it cannot use is left out alone
    REQUIRE(Storage(folder).write(
        "console.json", "{\"history\":[1,\"one\"],\"binds\":[2,{\"key\":\"Nonsense\",\"line\":\"a\"},"
                        "{\"key\":\"`\",\"line\":\"b\"},{\"key\":\"F5\",\"line\":\"c\"}]}"));
    ConsoleState state;
    state.use_storage(folder);
    CHECK(state.history() == Lines{"one"});
    CHECK(state.binds().size() == 1);
    CHECK(state.bound(SDL_SCANCODE_F5) != nullptr);
}

TEST_CASE("Tab puts in each candidate in turn, and moves on from an only one") {
    CommandRegistry commands;
    const auto run = [](const auto &, const auto &) {};
    const auto fruit = [](std::string_view) { return Lines{"apple", "apricot", "blood orange"}; };
    REQUIRE(commands.add({"pick",
                          "",
                          cogs::debug::Tier::Display,
                          {{"fruit", cogs::debug::ArgumentType::Choice, false, fruit}},
                          run}));
    REQUIRE(commands.add({"play", "", cogs::debug::Tier::Display, {}, run}));

    LineCompleter completer;
    CHECK(tab(completer, commands, "p") == "pick");
    CHECK(completer.candidates() == Lines{"pick", "play"});
    CHECK(tab(completer, commands, "pick") == "play");
    CHECK(completer.selected() == 1);
    CHECK(tab(completer, commands, "play") == "pick");
    completer.line_is("pick");
    CHECK(completer.candidates().size() == 2);
    completer.line_is("pick ");
    CHECK(completer.candidates().empty());

    CHECK(tab(completer, commands, "pi") == "pick ");
    CHECK(tab(completer, commands, "pick ") == "pick apple");
    CHECK(tab(completer, commands, "pick apple") == "pick apricot");
    CHECK(tab(completer, commands, "pick b") == "pick \"blood orange\" ");
    CHECK(tab(completer, commands, "pick z") == "nothing");

    // the cursor inside the line: what is after it stays
    const std::optional<LineCompleter::Result> inside = completer.next(commands, "pi apple", 2);
    REQUIRE(inside);
    CHECK(inside->line == "pick apple");
    CHECK(inside->cursor == 4);
}
