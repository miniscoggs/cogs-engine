// Drives an App through AppHost on SDL's dummy video driver: per-frame input, a replaced action
// map, and a --simulate script checked against the actions init() bound.

#include "cogs/core/app_host.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr cogs::input::Binding jump_bindings[] = {
    {"jump", cogs::input::InputSource::Key, SDL_SCANCODE_J},
    {"jump", cogs::input::InputSource::GamepadButton, SDL_GAMEPAD_BUTTON_SOUTH},
};

struct Record {
    std::vector<bool> frame_jumps; // pressed(jump) in each frame() call
    int ticks = 0;
    int renders = 0;
    std::vector<std::string> commands; // each with the frames rendered before it
};

Record record; // the host owns the app, so it reports here

class JumpApp final : public cogs::App {
  public:
    explicit JumpApp(bool every_frame) : App(config_for(every_frame)) {}

    cogs::AppResult init() override {
        set_action_map(cogs::input::ActionMap(jump_bindings)); // as a script binds its actions
        jump_ = action_map().find("jump");
        return action_map().action_count() == 1 ? cogs::AppResult::Continue
                                                : cogs::AppResult::Failure;
    }
    void frame(std::uint64_t) override { record.frame_jumps.push_back(input().pressed(jump_)); }
    void command(std::string_view line) override {
        record.commands.push_back(std::to_string(record.renders) + " " + std::string(line));
    }
    void tick() override { ++record.ticks; }
    void render(double) override { ++record.renders; }

  private:
    static cogs::AppConfig config_for(bool every_frame) {
        cogs::AppConfig config;
        config.tick_rate = 1; // so a short run never ticks
        config.input_every_frame = every_frame;
        return config;
    }

    cogs::input::ActionId jump_ = cogs::input::no_action;
};

bool every_frame_setting = false;
std::unique_ptr<cogs::App> make_jump_app() {
    return std::make_unique<JumpApp>(every_frame_setting);
}

std::string write_script(const char *name, const char *text) {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path) << text;
    return path.string();
}

// Runs the app for `frames` frames with `script` as --simulate and `frame_ms`, if any, as
// --frame-ms; the host's init result.
SDL_AppResult run(bool every_frame, const std::string &script, int frames,
                  std::string frame_ms = "") {
    record = {};
    every_frame_setting = every_frame;
    std::string program = "cogs_tests";
    std::string flag = "--simulate";
    std::string path = script;
    std::string startup = "+first command";
    std::string frame_flag = "--frame-ms";
    std::vector<char *> argv = {program.data(), flag.data(), path.data(), startup.data()};
    if (!frame_ms.empty()) {
        argv.push_back(frame_flag.data());
        argv.push_back(frame_ms.data());
    }
    void *state = nullptr;
    SDL_AppResult result =
        cogs::AppHost::init(&state, make_jump_app, static_cast<int>(argv.size()), argv.data());
    for (int frame = 0; result == SDL_APP_CONTINUE && frame < frames; ++frame) {
        cogs::AppHost::iterate(state);
    }
    cogs::AppHost::quit(state, result);
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
    return result;
}

struct DummyVideo {
    DummyVideo() { SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"); }
    ~DummyVideo() { SDL_ResetHint(SDL_HINT_VIDEO_DRIVER); }
    DummyVideo(const DummyVideo &) = delete;
    DummyVideo &operator=(const DummyVideo &) = delete;
};

} // namespace

TEST_CASE("with input every frame, frame() sees each frame's input even when nothing ticks") {
    DummyVideo video;
    const std::string script = write_script("cogs_app_frame_test.txt", "1 jump\n3 jump\n");
    REQUIRE(run(true, script, 5) == SDL_APP_CONTINUE);
    CHECK(record.frame_jumps == std::vector<bool>{false, true, false, true, false});
    CHECK(record.ticks == 0);
    CHECK(record.renders == 5);
}

TEST_CASE("startup commands run before the first frame, scripted ones before theirs") {
    DummyVideo video;
    const std::string script =
        write_script("cogs_app_frame_test.txt", "2 command then this\n0 command second\n");
    REQUIRE(run(true, script, 4) == SDL_APP_CONTINUE);
    CHECK(record.commands == std::vector<std::string>{"0 first command", "0 second", "2 then this"});
}

TEST_CASE("--frame-ms ticks by the frames run, not by the real time they took") {
    DummyVideo video;
    const std::string script = write_script("cogs_app_frame_test.txt", "1 jump\n");
    REQUIRE(run(true, script, 9, "250") == SDL_APP_CONTINUE);
    CHECK(record.ticks == 2); // at one a second
    CHECK(record.renders == 9);
}

TEST_CASE("a scripted controller drives an app with no real one connected") {
    DummyVideo video;
    const std::string script = write_script("cogs_app_frame_test.txt", "1 pad south\n");
    REQUIRE(run(true, script, 3) == SDL_APP_CONTINUE);
    CHECK(record.frame_jumps == std::vector<bool>{false, true, false});
}

TEST_CASE("by default frame() is not called and input waits for a tick") {
    DummyVideo video;
    const std::string script = write_script("cogs_app_frame_test.txt", "1 jump\n");
    REQUIRE(run(false, script, 3) == SDL_APP_CONTINUE);
    CHECK(record.frame_jumps.empty());
    CHECK(record.renders == 3);
}

TEST_CASE("a --simulate script is checked against the actions init() bound") {
    DummyVideo video;
    // `confirm` is in the default map, which init() replaced
    const std::string script = write_script("cogs_app_frame_bad.txt", "0 confirm\n");
    CHECK(run(true, script, 1) == SDL_APP_FAILURE);
}
