// Commands defined in TypeScript, with no window or GPU: the fixture game in
// tests/fixtures/debug_tools, bundled from its debug entry, and a bare CommandRegistry.

#include "../view/view_test_support.h"

#include "cogs/audio/audio.h"
#include "cogs/debug/commands.h"
#include "cogs/debug/script_commands.h"
#include "cogs/game/game_runtime.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using cogs::debug::CommandRegistry;
using cogs::debug::ScriptCommands;
using cogs::game::GameRuntime;
using cogs::game::GameRuntimeOptions;
using Lines = std::vector<std::string>;

namespace {

const std::string bundle_path = std::string(COGS_TEST_DEBUG_TOOLS_DIR) + "/debug_tools.lua";
constexpr std::uint64_t tick_ns = 1'000'000'000 / 30 + 1; // one of the fixture's 30 a second

struct CommandsFixture : cogs::test::ViewFixture {
    cogs::audio::Audio audio;
    CommandRegistry registry;
    std::unique_ptr<GameRuntime> runtime;
    ScriptCommands commands{registry, runtime};

    // `dev_tier` stands for a library that may change the game being linked
    explicit CommandsFixture(bool dev_tier = true) {
        if (dev_tier) {
            registry.allow_dev_tier();
        }
        runtime = make_runtime();
        REQUIRE(runtime->load_file(bundle_path));
        CHECK(registry.find("echo") == nullptr); // not before its runtime is the running one
        commands.adopt();
    }

    std::unique_ptr<GameRuntime> make_runtime() {
        GameRuntimeOptions options;
        options.modules = {commands.module_factory()};
        options.pause_on_error = true;
        return std::make_unique<GameRuntime>(assets, audio, options);
    }

    // what a line prints
    Lines run(std::string_view line) {
        registry.clear_scrollback();
        registry.run(line);
        return {registry.scrollback().begin() + 1, registry.scrollback().end()}; // past its echo
    }
    Lines complete(std::string_view line) { return registry.complete(line).candidates; }

    // the error a chunk of Lua raises in the running script, or an empty string
    std::string failure(std::string_view code) {
        const cogs::script::ScriptResult result =
            runtime->script().load(std::string(code) + "\nreturn {}", "chunk.lua");
        return result.error ? result.error->message : "";
    }
};

bool contains(const std::string &text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("script commands: the module's natives are the ones its typings declare") {
    CommandsFixture fixture;
    CHECK(fixture.runtime->undeclared_natives() == Lines{});
    CHECK(fixture.runtime->missing_natives() == Lines{});
}

TEST_CASE("script commands: a script's command runs with typed values and prints") {
    CommandsFixture fixture;
    CHECK(fixture.run("echo hello  there") == Lines{"hello  there"});
    CHECK(fixture.run("types 3 2 on f5 \"two words\"") ==
          Lines{"number 3, number 2.0, boolean true, string F5, string two words"});
    CHECK(fixture.run("types 3 0.5 off \"left shift\"") ==
          Lines{"number 3, number 0.5, boolean false, string Left Shift"});
    CHECK(fixture.run("types many 2 on F5").back() ==
          "usage: types <int> <number> <bool> <key> [word]");
    CHECK(fixture.run("help pick") == Lines{"there is no command 'help'; try list"});
    CHECK(fixture.registry.find("pick")->help == "takes a part out of the box");
    CHECK(fixture.registry.find("pick")->tier == cogs::debug::Tier::Dev);
    CHECK(fixture.registry.find("echo")->tier == cogs::debug::Tier::Display);
}

TEST_CASE("script commands: a choice is completed and checked from the game's state") {
    CommandsFixture fixture;
    CHECK(fixture.complete("pick ") == Lines{"axle", "bolt", "bracket"});
    CHECK(fixture.complete("pick b") == Lines{"bolt", "bracket"});
    CHECK(fixture.run("pick bolt") == Lines{"picked bolt"});
    CHECK(fixture.complete("pick b") == Lines{"bracket"});
    CHECK(fixture.run("pick bolt").back() == "usage: pick <part>");
    CHECK(fixture.runtime->error_count() == 0);
}

TEST_CASE("script commands: a dev command is left out of a build that may only show the game") {
    CommandsFixture fixture(false);
    CHECK(fixture.registry.find("pick") == nullptr);
    CHECK(fixture.run("pick bolt") == Lines{"there is no command 'pick'; try list"});
    CHECK(fixture.run("echo still here") == Lines{"still here"});
    CHECK(fixture.runtime->error_count() == 0);
}

TEST_CASE("script commands: one that throws is counted and prints a line, and the game runs on") {
    CommandsFixture fixture;
    fixture.runtime->frame(tick_ns);
    CHECK(fixture.run("fail") == Lines{"fail failed: Error: failed on purpose"});
    CHECK(fixture.runtime->error_count() == 1);
    CHECK(fixture.runtime->last_error()->label == "command fail");
    CHECK(contains(fixture.runtime->last_error()->traceback, "src/debug/commands.ts"));

    CHECK(fixture.complete("fail_choice ") == Lines{});
    CHECK(fixture.registry.scrollback().back() ==
          "fail_choice failed: Error: no choices on purpose");

    const std::uint64_t ticks = fixture.runtime->clock().tick_count();
    fixture.runtime->frame(tick_ns);
    CHECK(fixture.runtime->clock().tick_count() == ticks + 1);
    CHECK_FALSE(fixture.runtime->held_by_error());
    CHECK(fixture.runtime->recovery_rungs().empty());

    // an error of the game's own still holds it
    fixture.runtime->script().report_error({"a hook", "broken on purpose", ""});
    fixture.runtime->frame(tick_ns);
    CHECK(fixture.runtime->held_by_error());
}

TEST_CASE("script commands: a reloaded script's commands replace the old one's") {
    CommandsFixture fixture;
    const std::size_t count = fixture.registry.commands().size();
    {
        // a new version that fails to load leaves the running one's alone
        const std::unique_ptr<GameRuntime> broken = fixture.make_runtime();
        CHECK_FALSE(broken->load("error('broken on purpose')", "broken.lua"));
    }
    CHECK(fixture.run("pick axle") == Lines{"picked axle"});

    std::unique_ptr<GameRuntime> fresh = fixture.make_runtime();
    REQUIRE(fresh->load_file(bundle_path));
    CHECK(fixture.complete("pick a") == Lines{}); // still the old one's
    fixture.runtime = std::move(fresh);
    CHECK(fixture.registry.commands().empty()); // the old ones went with their script
    fixture.commands.adopt();
    CHECK(fixture.registry.commands().size() == count);
    CHECK(fixture.complete("pick a") == Lines{"axle"});

    fixture.runtime.reset();
    CHECK(fixture.registry.commands().empty());
}

TEST_CASE("script commands: a malformed definition is a script error, and one made late is added") {
    CommandsFixture fixture;
    fixture.registry.add({"taken", "the engine's own", cogs::debug::Tier::Display, {},
                          [](const auto &, const auto &) {}});
    const auto failure = [&fixture](std::string_view arguments) {
        return fixture.failure("cogs_native.debug_define_command(" + std::string(arguments) + ")");
    };
    CHECK(contains(failure("'taken', '', 'dev', {}"), "already one of that name"));
    CHECK(contains(failure("'echo', '', 'dev', {}"), "already one of that name"));
    CHECK(contains(failure("'two words', '', 'dev', {}"), "not one word"));
    CHECK(contains(failure("'late', '', 'often', {}"), "must be display or dev"));
    CHECK(contains(failure("'late', '', 'dev', {{ name = 'a', type = 'colour' }}"),
                   "there is no type 'colour'"));
    CHECK(contains(failure("'late', '', 'dev', {{ type = 'int' }}"), "name must be text"));
    CHECK(fixture.registry.find("late") == nullptr);
    CHECK(failure("'late', '', 'dev', {}") == "");
    CHECK(fixture.registry.find("late") != nullptr);
}

TEST_CASE("script commands: without the library the script says which one it needs") {
    CommandsFixture fixture;
    GameRuntime bare(fixture.assets, fixture.audio);
    CHECK_FALSE(bare.load_file(bundle_path));
    CHECK(contains(bare.last_error()->message, "cogs_debug_script"));
}
