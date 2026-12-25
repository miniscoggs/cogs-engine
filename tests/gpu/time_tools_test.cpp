// The write tools' time commands on the scripted app fixture. They draw nothing, but the debug host
// they are added to links WebGPU, which cogs_tests does not.

#include "../view/view_test_support.h"

#include "cogs/audio/audio.h"
#include "cogs/debug/debug_host.h"
#include "cogs/debug/tools.h"
#include "cogs/game/game_runtime.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using cogs::PauseReason;
using cogs::game::GameRuntime;

namespace {

const std::string bundle_path = std::string(COGS_TEST_SCRIPTED_APP_DIR) + "/scripted_app.lua";
constexpr float tween_seconds = 100.0f;

struct ToolsFixture : cogs::test::ViewFixture {
    cogs::audio::Audio audio;
    cogs::debug::DebugHost host;
    std::unique_ptr<GameRuntime> runtime;
    std::vector<std::function<void()>> before_load;
    std::vector<std::function<void()>> before_frame;
    std::vector<std::function<void()>> after_load;
    std::vector<std::function<void()>> before_close;
    std::vector<cogs::game::RuntimeModuleFactory> modules;
    std::string replay_path;
    bool resume = false;
    std::map<std::string, std::string> summary;

    ToolsFixture() {
        cogs::debug::register_tools({host, runtime, assets, audio, bundle_path, before_load,
                                     before_frame, [] {}, after_load, before_close, modules,
                                     replay_path, resume, summary});
        CHECK(run("pause") == "there is no game running");
        cogs::game::GameRuntimeOptions options;
        options.modules = modules;
        options.pause_on_error = true;
        runtime = std::make_unique<GameRuntime>(assets, audio, options);
        REQUIRE(runtime->load_file(bundle_path));
    }

    // the last line a command prints
    std::string run(std::string_view line) {
        host.commands().run(line);
        return host.commands().scrollback().back();
    }

    // as ScriptedApp does; the ticks run
    std::uint32_t frame() {
        for (const std::function<void()> &step : before_frame) {
            step();
        }
        const auto rate = static_cast<std::uint64_t>(runtime->clock().ticks_per_second());
        return runtime->frame(1'000'000'000 / rate + 1).ticks;
    }

    std::uint32_t frames(int count) {
        std::uint32_t ticks = 0;
        for (int index = 0; index < count; ++index) {
            const std::uint32_t ran = frame();
            CHECK(ran <= 1); // one a frame, so that each can be seen
            ticks += ran;
        }
        return ticks;
    }
};

} // namespace

TEST_CASE("time tools: the module's natives are the ones its typings declare") {
    ToolsFixture fixture;
    CHECK(fixture.runtime->undeclared_natives().empty());
    CHECK(fixture.runtime->missing_natives().empty());
}

TEST_CASE("time tools: step runs exactly the ticks asked for and stays paused") {
    ToolsFixture fixture;
    CHECK(fixture.frame() == 1);
    CHECK(fixture.run("pause") == "paused");
    CHECK(fixture.frames(5) == 0);
    CHECK(fixture.run("step") == "stepping 1 tick");
    CHECK(fixture.frames(5) == 1);
    CHECK(fixture.run("step 3") == "stepping 3 ticks");
    CHECK(fixture.frames(10) == 3);
    CHECK(fixture.run("step 0") == "step: <count> must be at least 1");
    CHECK(fixture.frames(3) == 0);
    CHECK(fixture.run("resume") == "resumed");
    CHECK(fixture.frame() == 1);
}

TEST_CASE("time tools: step pauses a running game, and pause drops the steps left") {
    ToolsFixture fixture;
    fixture.run("step 5");
    CHECK(fixture.runtime->held_by_tools());
    CHECK(fixture.frames(2) == 2);
    fixture.run("pause");
    CHECK(fixture.frames(5) == 0);
}

TEST_CASE("time tools: tweens move only with the ticks stepped while the tools pause the game") {
    ToolsFixture fixture;
    const cogs::view::NodeHandle node =
        fixture.runtime->tree().create(fixture.runtime->tree().root(cogs::view::ViewRoot::World));
    fixture.runtime->tweens().move_to(fixture.runtime->tree(), node, {tween_seconds, 0.0f},
                                      {tween_seconds});
    const auto position = [&] { return fixture.runtime->tree().local_transform(node)->position.x; };
    fixture.run("pause");
    fixture.frames(5);
    CHECK(position() == doctest::Approx(0.0f));
    fixture.run("step 3");
    fixture.frames(10);
    const double tick_seconds = fixture.runtime->clock().tick_seconds();
    CHECK(position() == doctest::Approx(3.0 * tick_seconds));

    // a pause of the game's own leaves them running
    fixture.run("resume");
    fixture.runtime->clock().pause(PauseReason::Menu);
    fixture.frames(2);
    CHECK(position() == doctest::Approx(5.0 * tick_seconds).epsilon(0.001));
    CHECK(fixture.run("resume") == "resumed, but the game itself is paused");
}

TEST_CASE("time tools: timescale takes 0 to 8") {
    ToolsFixture fixture;
    CHECK(fixture.run("timescale 0.5") == "time scale 0.5");
    CHECK(fixture.runtime->clock().time_scale() == 0.5);
    CHECK(fixture.run("timescale 9") == "timescale: <factor> must be from 0 to 8");
    CHECK(fixture.run("timescale -1") == "timescale: <factor> must be from 0 to 8");
    CHECK(fixture.runtime->clock().time_scale() == 0.5);
    CHECK(fixture.run("timescale 8") == "time scale 8");
}
