#include "cogs/core/app.h"

#include <doctest/doctest.h>

#include <initializer_list>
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

TEST_CASE("--overlay starts the debug overlay shown") {
    CHECK(parse({"--overlay", "--frames", "5", "--exit"}).overlay);
    CHECK_FALSE(parse({}).overlay);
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
