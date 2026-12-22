// GameRuntime with no window or GPU: the fixture game in tests/fixtures/scripted_app drives the
// natives, the frame batch and guard, and C++ reads back what the script did.

#include "cogs/assets/assets.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/game/game_runtime.h"
#include "cogs/input/input.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

using cogs::game::GameRuntime;
using cogs::game::GameRuntimeOptions;
using cogs::script::ScriptResult;
using cogs::script::ScriptValue;

namespace {

const std::string bundle_path = std::string(COGS_TEST_SCRIPTED_APP_DIR) + "/scripted_app.lua";

// a tick of the fixture game's 30 a second, rounded up so whole multiples run that many ticks
constexpr std::uint64_t tick_ns = 1'000'000'000 / 30 + 1;
constexpr cogs::view::Vec2 window = {128.0f, 128.0f}; // twice the fixture's 64 by 64 design

// Decodes for real and uploads nowhere.
class CpuTextureLoader final : public cogs::assets::TextureLoader {
  public:
    bool decode(std::span<const std::uint8_t> file, cogs::assets::DecodedImage &image,
                std::string &error) const override {
        return cogs::assets::decode_png(file, image, error);
    }
    bool upload(const cogs::assets::DecodedImage &image, cogs::assets::Texture &texture,
                std::string &) override {
        texture.width = image.width;
        texture.height = image.height;
        return true;
    }
};

// Collects SDL log lines while alive.
class LogCapture {
  public:
    LogCapture() {
        SDL_GetLogOutputFunction(&previous_, &previous_data_);
        SDL_SetLogOutputFunction(capture, this);
    }
    ~LogCapture() { SDL_SetLogOutputFunction(previous_, previous_data_); }
    LogCapture(const LogCapture &) = delete;
    LogCapture &operator=(const LogCapture &) = delete;

    std::size_t count(std::string_view text) const {
        std::size_t found = 0;
        for (const std::string &line : lines_) {
            found += line.find(text) != std::string::npos ? 1 : 0;
        }
        return found;
    }

  private:
    static void SDLCALL capture(void *user_data, int, SDL_LogPriority, const char *message) {
        static_cast<LogCapture *>(user_data)->lines_.emplace_back(message);
    }

    SDL_LogOutputFunction previous_ = nullptr;
    void *previous_data_ = nullptr;
    std::vector<std::string> lines_;
};

// The services a runtime needs, and the fixture game loaded into one.
struct Fixture {
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}}; // decoded inside pump(), as on web
    cogs::audio::Audio audio;                     // never opened: plays nothing
    GameRuntime runtime;

    explicit Fixture(GameRuntimeOptions options = {}) : runtime(assets, audio, options) {
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        REQUIRE(runtime.load_file(bundle_path));
        runtime.set_action_map(runtime.action_map());
    }

    ScriptValue call(std::string_view function, std::vector<ScriptValue> arguments = {}) {
        ScriptResult result = runtime.script().call(function, arguments);
        std::string message = result.error ? result.error->message : "";
        INFO(message);
        REQUIRE(result.ok());
        return result.value;
    }

    std::string events() { return std::get<std::string>(call("takeEvents")); }
    std::int64_t integer(std::string_view function) {
        return std::get<std::int64_t>(call(function));
    }
};

SDL_Event key_event(SDL_Scancode scancode, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = scancode;
    event.key.down = down;
    return event;
}

SDL_Event mouse_button_event(std::uint8_t button, bool down, float x, float y) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = button;
    event.button.down = down;
    event.button.x = x;
    event.button.y = y;
    return event;
}

bool contains(const std::string &text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("every native the runtime registers is declared in native.d.ts, and the reverse") {
    Fixture fixture;
    CHECK(fixture.runtime.undeclared_natives() == std::vector<std::string>{});
    CHECK(fixture.runtime.missing_natives() == std::vector<std::string>{});
}

TEST_CASE("startGame configures the app and binds its actions by name") {
    Fixture fixture;
    const cogs::game::GameSetup &setup = fixture.runtime.setup();
    CHECK(setup.started);
    CHECK(setup.title == "Scripted fixture");
    CHECK(setup.design_size.x == 64.0f);
    CHECK(setup.tick_rate == 30);
    cogs::input::ActionMap map = fixture.runtime.action_map();
    CHECK(map.find("jump") != cogs::input::no_action);
    CHECK(map.find("bump") != cogs::input::no_action);
    CHECK(map.find("confirm") != cogs::input::no_action); // the engine's defaults stay
    CHECK(fixture.runtime.node_count() == 2);             // the frame and box start() made
}

TEST_CASE("a bundle that does not call startGame does not start") {
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntime runtime(assets, audio);
    LogCapture log;
    CHECK_FALSE(runtime.load("return {}", "empty.lua"));
    CHECK(log.count("did not call startGame") == 1);
}

TEST_CASE("the frame batch carries ticks and input events in arrival order") {
    Fixture fixture;
    cogs::input::Input input(fixture.runtime.action_map());
    input.set_pointer_space(window.x, window.y, 1.0f);
    input.handle_event(key_event(SDL_SCANCODE_B, true));
    input.handle_event(mouse_button_event(SDL_BUTTON_LEFT, true, 64.0f, 32.0f));
    input.handle_event(key_event(SDL_SCANCODE_B, false));
    cogs::input::InputFrame frame;
    input.end_frame(frame);

    cogs::view::DisplayMetrics metrics;
    metrics.pixel_size = window;
    metrics.display_scale = 2.0f;
    fixture.runtime.tree().set_metrics(metrics);
    fixture.runtime.queue_input(frame);
    cogs::game::FrameReport report = fixture.runtime.frame(tick_ns * 3);
    CHECK(report.called);
    CHECK(report.ticks == 3);
    CHECK(fixture.integer("ticks") == 3);
    CHECK(fixture.integer("frames") == 1);
    // the bump action's events come back through dispatch, between its press and release
    CHECK(fixture.events() == "resize 64x64 of 128x128 at 2.00 1.00 safe 0,0,0,0\n"
                              "actionPressed bump\n"
                              "game bumped 1\n"
                              "pointerDown 0 32,16\n"
                              "actionPressed pointer_press\n"
                              "actionReleased bump");
    CHECK(fixture.events().empty()); // each event is handed over once
}

TEST_CASE("a script reads the metrics set before it loads, and hears of each change once") {
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntime runtime(assets, audio);
    auto call = [&](std::string_view function, std::vector<ScriptValue> arguments = {}) {
        ScriptResult result = runtime.script().call(function, arguments);
        REQUIRE(result.ok());
        return std::get<std::string>(result.value);
    };
    cogs::view::DisplayMetrics metrics;
    metrics.pixel_size = {1600.0f, 900.0f};
    metrics.display_scale = 2.0f;
    metrics.safe_insets = {0.0f, 88.0f, 8.0f, 40.0f};
    runtime.tree().set_metrics(metrics);
    REQUIRE(runtime.load_file(bundle_path));
    CHECK(call("metricsAtStart") == "800x450 of 1600x900 at 2.00 1.00 safe 0,44,4,20");
    runtime.frame(0);
    CHECK(call("takeEvents").empty());

    metrics.safe_insets.top = 0.0f;
    runtime.tree().set_metrics(metrics);
    runtime.frame(0);
    CHECK(call("takeEvents") == "resize 800x450 of 1600x900 at 2.00 1.00 safe 0,0,4,20");
    metrics.display_scale = 1.0f;
    runtime.tree().set_metrics(metrics);
    runtime.frame(0);
    CHECK(call("takeEvents") == "resize 1600x900 of 1600x900 at 1.00 1.00 safe 0,0,8,40");
    runtime.tree().set_metrics(metrics);
    runtime.frame(0);
    CHECK(call("takeEvents").empty());

    // the UI scale is held to its range, readable at once, and announced on the next frame
    CHECK(call("changeUiScale", {1.25}) == "1280x720 of 1600x900 at 1.00 1.25 safe 0,0,6,32");
    runtime.frame(0);
    CHECK(call("takeEvents") == "resize 1280x720 of 1600x900 at 1.00 1.25 safe 0,0,6,32");
    CHECK(contains(call("changeUiScale", {9.0}), "at 1.00 1.50"));
    CHECK(contains(call("changeUiScale", {0.1}), "at 1.00 0.75"));
}

TEST_CASE("a script sizes a node and draws a box in it") {
    Fixture fixture;
    CHECK(std::get<std::string>(fixture.call("dressNode")) == "none 40x20 none");
    cogs::render::SpriteVector sprites{
        cogs::StdAllocator<cogs::render::Sprite>(cogs::MemCategory::scenes)};
    fixture.runtime.tree().collect(cogs::view::ViewRoot::Screen, fixture.assets, sprites);
    REQUIRE(sprites.size() == 2); // the box start() made, then this one
    const cogs::render::Sprite &box = sprites[1];
    CHECK(box.shading == cogs::render::SpriteShading::Box);
    CHECK(box.size == cogs::render::Vec2{30.0f, 10.0f});
    CHECK(box.corner_radius == 4.0f);
    CHECK(box.border_width == 2.0f);
    CHECK(box.color.r == 1.0);
    CHECK(box.border_color.b == 1.0);
}

TEST_CASE("pausing the clock stops ticks, and backgrounding pauses it from C++") {
    Fixture fixture;
    fixture.call("setMenuPause", {true});
    CHECK(fixture.runtime.frame(tick_ns * 2).ticks == 0);
    fixture.call("setMenuPause", {false});
    CHECK(fixture.runtime.frame(tick_ns * 2).ticks == 2);

    fixture.runtime.set_backgrounded(true);
    CHECK(fixture.runtime.clock().paused_for(cogs::PauseReason::Background));
    CHECK(fixture.runtime.frame(tick_ns * 2).ticks == 0);
    fixture.runtime.set_backgrounded(false);
    CHECK(fixture.runtime.frame(tick_ns).ticks == 1);
    CHECK(fixture.events() == "backgrounded\nforegrounded");
    CHECK(fixture.integer("ticks") == 3);
}

TEST_CASE("a throwing hook is logged with its TypeScript line, counted and skipped") {
    Fixture fixture;
    LogCapture log;
    fixture.call("failNextFrame");
    fixture.runtime.frame(tick_ns);
    CHECK(fixture.runtime.error_count() == 1);
    CHECK(log.count("frame hook failed on purpose") == 1);
    CHECK(log.count("tests/fixtures/scripted_app/src/main.ts:") >= 1);
    fixture.runtime.frame(tick_ns);
    CHECK(fixture.integer("frames") == 2); // the next frame ran as usual
    CHECK(fixture.runtime.error_count() == 1);
}

TEST_CASE("an action the rules reject is logged and changes nothing") {
    Fixture fixture;
    LogCapture log;
    CHECK_FALSE(std::get<bool>(fixture.call("refuse")));
    CHECK(log.count("refuse rejected") == 1);
}

TEST_CASE("using a destroyed node is a script error naming the function and the TypeScript line") {
    GameRuntimeOptions options;
    options.strict_handles = true;
    Fixture fixture(options);
    ScriptResult result = fixture.runtime.script().call("moveDestroyedNode");
    REQUIRE_FALSE(result.ok());
    INFO(result.error->message);
    INFO(result.error->traceback);
    CHECK(contains(result.error->message, "cogs_native.node_set_position"));
    CHECK(contains(result.error->message, "destroyed node"));
    CHECK(contains(result.error->traceback, "tests/fixtures/scripted_app/src/misuse.ts:10"));
}

TEST_CASE("a handle of the wrong kind is a script error") {
    GameRuntimeOptions options;
    options.strict_handles = true;
    Fixture fixture(options);
    ScriptResult result = fixture.runtime.script().call("useTextureAsNode");
    REQUIRE_FALSE(result.ok());
    CHECK(contains(result.error->message, "cogs_native.node_set_position: argument 1 is a texture "
                                          "handle, not a node"));
}

TEST_CASE("leniently, a destroyed node is logged once and the call does nothing") {
    GameRuntimeOptions options;
    options.strict_handles = false;
    Fixture fixture(options);
    LogCapture log;
    fixture.call("moveDestroyedNode");
    fixture.call("moveDestroyedNode");
    CHECK(log.count("cogs_native.node_set_position: argument 1 is a destroyed node") == 1);
    CHECK(fixture.runtime.error_count() == 0);
}

TEST_CASE("destroying a node from the script destroys its subtree") {
    Fixture fixture;
    std::size_t before = fixture.runtime.node_count();
    std::int64_t parent = fixture.integer("makeTree");
    CHECK(fixture.runtime.node_count() == before + 10);
    fixture.call("destroyTree", {parent});
    CHECK(fixture.runtime.node_count() == before);
}

TEST_CASE("finished tweens reach the script in the frame batch; a cancelled one never does") {
    Fixture fixture;
    fixture.call("startTweens");
    fixture.runtime.frame(150'000'000);
    CHECK(fixture.events() == "fade finished");
    CHECK(std::get<double>(fixture.call("boxOpacity")) == doctest::Approx(0.5));
    fixture.runtime.frame(100'000'000);
    CHECK(fixture.events() == "timer finished");
    fixture.runtime.frame(100'000'000);
    CHECK(fixture.events().empty());
}

TEST_CASE("assets load into a script's scope and unload with it") {
    Fixture fixture;
    CHECK(std::get<std::string>(fixture.call("loadAndRelease")) == "loading unloaded");
    std::size_t before = fixture.runtime.node_count();
    fixture.call("makeLabel");
    CHECK(fixture.runtime.node_count() == before + 1);
}

TEST_CASE("the script reports its scene stack for the exit summary") {
    Fixture fixture;
    CHECK(fixture.runtime.scene_stack().empty());
    fixture.call("reportScenes");
    CHECK(fixture.runtime.scene_stack() == std::vector<std::string>{"title", "play \"one\""});
}
