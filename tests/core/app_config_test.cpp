#include "cogs/core/app.h"

#include <doctest/doctest.h>

#include <array>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

cogs::CommandLine parse(std::initializer_list<const char *> arguments) {
    std::vector<const char *> argv = {"playground"};
    argv.insert(argv.end(), arguments.begin(), arguments.end());
    return cogs::parse_command_line(static_cast<int>(argv.size()), argv.data());
}

} // namespace

TEST_CASE("no arguments run until closed") {
    cogs::CommandLine command_line = parse({});
    CHECK(command_line.error.empty());
    CHECK(command_line.frames == 0);
    CHECK_FALSE(command_line.exit);
    CHECK(command_line.exit_after_frames() == 0);
}

TEST_CASE("--frames N --exit quits after N frames") {
    cogs::CommandLine command_line = parse({"--frames", "5", "--exit"});
    CHECK(command_line.error.empty());
    CHECK(command_line.frames == 5);
    CHECK(command_line.exit);
    CHECK(command_line.exit_after_frames() == 5);
}

TEST_CASE("flag order does not matter") {
    cogs::CommandLine command_line = parse({"--exit", "--frames", "120"});
    CHECK(command_line.error.empty());
    CHECK(command_line.exit_after_frames() == 120);
}

TEST_CASE("--frames without --exit keeps running") {
    cogs::CommandLine command_line = parse({"--frames", "5"});
    CHECK(command_line.error.empty());
    CHECK(command_line.frames == 5);
    CHECK(command_line.exit_after_frames() == 0);
}

TEST_CASE("a bare --exit quits after one frame") {
    CHECK(parse({"--exit"}).exit_after_frames() == 1);
}

TEST_CASE("a frame count is required and must be a positive whole number") {
    CHECK_FALSE(parse({"--frames"}).error.empty());
    CHECK_FALSE(parse({"--frames", "0"}).error.empty());
    CHECK_FALSE(parse({"--frames", "-3"}).error.empty());
    CHECK_FALSE(parse({"--frames", "12x"}).error.empty());
    CHECK_FALSE(parse({"--frames", ""}).error.empty());
    CHECK_FALSE(parse({"--frames", "99999999999999999999999"}).error.empty());
    CHECK_FALSE(parse({"--frames", "--exit"}).error.empty());
}

TEST_CASE("--software and --capture FILE are parsed for the renderer") {
    cogs::CommandLine command_line =
        parse({"--frames", "30", "--exit", "--software", "--capture", "build/clear.png"});
    CHECK(command_line.error.empty());
    CHECK(command_line.software);
    CHECK(doctest::String(command_line.capture_path.c_str()) == "build/clear.png");
    CHECK(command_line.exit_after_frames() == 30);

    cogs::CommandLine defaults = parse({});
    CHECK_FALSE(defaults.software);
    CHECK(defaults.capture_path.empty());
}

TEST_CASE("--replay takes the file to play") {
    CHECK(parse({"--replay", "build/report.json", "--exit"}).replay_path == "build/report.json");
    CHECK(parse({}).replay_path.empty());
    CHECK_FALSE(parse({"--replay", "--exit"}).error.empty());
}

TEST_CASE("--resume is off unless given") {
    CHECK(parse({"--resume", "--exit"}).resume);
    CHECK_FALSE(parse({}).resume);
}

TEST_CASE("--debug is off unless given") {
    const cogs::CommandLine command_line = parse({"--debug", "+show", "perf", "--exit"});
    CHECK(command_line.debug);
    CHECK(command_line.ignored.empty());
    CHECK(command_line.startup_commands == std::vector<std::string>{"show perf"});
    CHECK_FALSE(parse({}).debug);
}

TEST_CASE("--overlay is the startup command that shows the stats") {
    CHECK(parse({"--overlay", "--frames", "5", "--exit"}).startup_commands ==
          std::vector<std::string>{"show perf"});
    CHECK(parse({}).startup_commands.empty());
}

TEST_CASE("a startup command runs from its + to the next argument starting with + or --") {
    const cogs::CommandLine command_line =
        parse({"--exit", "+show", "perf", "+stat", "fps", "on", "--frames", "5", "+timescale", "-1",
               "+list"});
    CHECK(command_line.error.empty());
    CHECK(command_line.ignored.empty());
    CHECK(command_line.exit_after_frames() == 5);
    CHECK(command_line.startup_commands ==
          std::vector<std::string>{"show perf", "stat fps on", "timescale -1", "list"});
}

TEST_CASE("a startup command's arguments are quoted again where the shell took quotes off") {
    const char *quoted = R"(a"b\c d)"; // outside CHECK, in which MSVC misreads raw strings
    const std::string expected = R"(say "two words" "" "a\"b\\c d" plain\path)";
    CHECK(parse({"+say", "two words", "", quoted, "plain\\path"}).startup_commands ==
          std::vector<std::string>{expected});
    // a whole command given as one argument is left as it is
    CHECK(parse({"+show perf"}).startup_commands == std::vector<std::string>{"show perf"});
}

TEST_CASE("--capture needs a file name") {
    CHECK_FALSE(parse({"--capture"}).error.empty());
    CHECK_FALSE(parse({"--capture", ""}).error.empty());
    CHECK_FALSE(parse({"--capture", "--exit"}).error.empty());
}

TEST_CASE("--scene NAME and --simulate FILE are parsed for the app") {
    cogs::CommandLine command_line =
        parse({"--scene", "f1_smoke", "--simulate", "tests/fixtures/f1_smoke.sim", "--exit"});
    CHECK(command_line.error.empty());
    CHECK(doctest::String(command_line.scene.c_str()) == "f1_smoke");
    CHECK(doctest::String(command_line.simulate_path.c_str()) == "tests/fixtures/f1_smoke.sim");
    CHECK(command_line.exit);

    cogs::CommandLine defaults = parse({});
    CHECK(defaults.scene.empty());
    CHECK(defaults.simulate_path.empty());
}

TEST_CASE("--scene and --simulate need a value") {
    CHECK_FALSE(parse({"--scene"}).error.empty());
    CHECK_FALSE(parse({"--scene", "--exit"}).error.empty());
    CHECK_FALSE(parse({"--simulate"}).error.empty());
    CHECK_FALSE(parse({"--simulate", ""}).error.empty());
}

TEST_CASE("--frame-ms takes a positive whole number") {
    CHECK(parse({"--frame-ms", "20"}).frame_ms == 20);
    CHECK(parse({}).frame_ms == 0);
    for (const char *bad : {"", "0", "-5", "2.5", "20ms", "--exit"}) {
        CHECK_FALSE(parse({"--frame-ms", bad}).error.empty());
    }
    CHECK_FALSE(parse({"--frame-ms"}).error.empty());
}

TEST_CASE("--no-error-pause is off unless given") {
    CHECK(parse({"--no-error-pause"}).no_error_pause);
    CHECK_FALSE(parse({}).no_error_pause);
}

TEST_CASE("--storage DIR says where a game keeps its files") {
    cogs::CommandLine command_line = parse({"--storage", "build/storage", "--exit"});
    CHECK(command_line.error.empty());
    CHECK(command_line.storage_dir == "build/storage");
    CHECK(command_line.exit);
    CHECK(parse({}).storage_dir.empty());
    CHECK_FALSE(parse({"--storage", "--exit"}).error.empty());
}

TEST_CASE("--size, --display-scale and --safe-area stand in for the window's own") {
    cogs::CommandLine command_line =
        parse({"--size", "1600x900", "--display-scale", "1.5", "--safe-area", "0,44.5,8,20"});
    CHECK(command_line.error.empty());
    CHECK(command_line.width == 1600);
    CHECK(command_line.height == 900);
    CHECK(command_line.display_scale == 1.5f);
    REQUIRE(command_line.safe_area.has_value());
    CHECK(*command_line.safe_area == std::array<float, 4>{0.0f, 44.5f, 8.0f, 20.0f});

    cogs::CommandLine defaults = parse({});
    CHECK(defaults.width == 0);
    CHECK(defaults.display_scale == 0.0f);
    CHECK_FALSE(defaults.safe_area.has_value());
}

TEST_CASE("a malformed size, scale or safe area is an error") {
    for (const char *size : {"1600", "1600x", "x900", "0x900", "1600x-9", "1600x900x2", "--exit"}) {
        CAPTURE(size);
        CHECK_FALSE(parse({"--size", size}).error.empty());
    }
    for (const char *scale : {"0", "-1", "big", "1.5x", "nan", "inf"}) {
        CAPTURE(scale);
        CHECK_FALSE(parse({"--display-scale", scale}).error.empty());
    }
    for (const char *insets : {"1,2,3", "1,2,3,4,5", "1,2,,4", "1,2,3,-4", "a,b,c,d"}) {
        CAPTURE(insets);
        CHECK_FALSE(parse({"--safe-area", insets}).error.empty());
    }
    CHECK_FALSE(parse({"--size"}).error.empty());
}

TEST_CASE("unknown arguments are kept aside, not rejected") {
    cogs::CommandLine command_line = parse({"-psn_0_12345", "--frames", "2", "--verbose"});
    CHECK(command_line.error.empty());
    CHECK(command_line.frames == 2);
    REQUIRE(command_line.ignored.size() == 2);
    CHECK(doctest::String(command_line.ignored[0].c_str()) == "-psn_0_12345");
    CHECK(doctest::String(command_line.ignored[1].c_str()) == "--verbose");
}

TEST_CASE("AppConfig defaults to a 1280x720 window at 60 ticks per second") {
    cogs::AppConfig config;
    CHECK(config.width == 1280);
    CHECK(config.height == 720);
    CHECK(config.tick_rate == 60);
    CHECK(config.max_ticks_per_frame == 8);
    CHECK(config.command_line.exit_after_frames() == 0);
}
