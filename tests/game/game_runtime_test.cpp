// GameRuntime with no window or GPU: the fixture game in tests/fixtures/scripted_app drives the
// natives, the frame batch and guard, and C++ reads back what the script did.

#include "cogs/assets/assets.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/version.h"
#include "cogs/game/crash_record.h"
#include "cogs/game/game_runtime.h"
#include "cogs/input/input.h"
#include "cogs/storage/storage.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_platform.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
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
        REQUIRE(vfs.mount(COGS_ENGINE_ASSETS_DIR));
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        REQUIRE(runtime.load_file(bundle_path));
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

SDL_Event mouse_motion_event(float x, float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = x;
    event.motion.y = y;
    return event;
}

// A script on the raw natives: a focusable, interactive button at 10,10 of 20x20 dp, and every
// event it is sent as a line of text.
constexpr std::string_view ui_script = R"lua(
local native = cogs_native
local lines = {}
native.app_configure("ui", "ui", 1280, 720, 0)
native.input_set_bindings({
    { action = "fire", context = "", source = "mouse:left" },
    { action = "alternate", context = "", source = "mouse:right" },
    { action = "tap", context = "", source = "touch" },
    { action = "pull", context = "", source = "drag" },
    { action = "accept", context = "", source = "Space" },
})
local button = native.node_create(native.node_root("screen"))
native.node_set_position(button, 10, 10)
native.node_set_size(button, 20, 20)
native.node_set_interactive(button, true)
native.node_set_focusable(button, true)
native.app_start(function(batch)
    for index = 1, batch.eventCount do
        local event = batch.events[index]
        local line = event.type
        if line:sub(1, 6) == "action" then
            line = line .. " " .. event.action
        elseif line:sub(1, 2) == "ui" then
            line = line .. (event.node == button and " button" or " " .. event.node)
        end
        if line:sub(1, 5) == "uiNav" then
            line = line .. " " .. event.direction
        elseif line == "inputDevice" then
            line = line .. " " .. event.device
        elseif line == "inputCaptured" then
            line = line .. " " .. event.binding
        elseif line:sub(1, 7) == "uiPress" or line:sub(1, 7) == "pointer" then
            line = string.format("%s %d %d,%d", line, event.id, event.x // 1, event.y // 1)
        end
        lines[#lines + 1] = line
    end
end, function() return "" end)
return {
    take = function()
        local text = table.concat(lines, "\n")
        lines = {}
        return text
    end,
    focus = function() return native.ui_focus(button) end,
    focusState = function()
        local where = native.ui_focused() == button and "button" or tostring(native.ui_focused())
        return where .. " " .. tostring(native.ui_focus_visible())
    end,
    scopeState = function()
        return native.ui_scope() == button and "button" or tostring(native.ui_scope())
    end,
    unfocus = function() return native.ui_focus(0) end,
    move = function(direction) return native.ui_move_focus(direction) end,
    inert = function(on) native.node_set_inert(button, on) end,
    scope = function(on) native.node_set_scope(button, on) end,
    destroy = function() native.node_destroy(button) end,
    rebind = function(source)
        native.input_set_bindings({ { action = "jump", context = "play", source = source } })
    end,
    contexts = function(name) native.input_set_contexts(name and { name } or {}) end,
    capture = function(device) native.input_capture(device) end,
    cancelCapture = function() native.input_cancel_capture() end,
    held = function(action) return native.input_held(action) end,
    label = function(source) return native.input_label(source) end,
    device = function() return native.input_device() end,
}
)lua";

// A runtime on ui_script with the input that feeds it, joined as ScriptedApp joins them.
struct UiFixture {
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    cogs::input::Input input;
    GameRuntime runtime{assets, audio};

    UiFixture() {
        REQUIRE(runtime.load(ui_script, "ui.lua"));
        runtime.connect_input(input);
        input.set_pointer_space(1280.0f, 720.0f, 1.0f);
        input.set_pointer_claim([this](cogs::input::PointerPosition position) {
            return runtime.claims_pointer(position);
        });
    }

    ScriptValue call(std::string_view function, std::vector<ScriptValue> arguments = {}) {
        ScriptResult result = runtime.script().call(function, arguments);
        REQUIRE(result.ok());
        return result.value;
    }
    // runs a frame on the events and returns what the script was sent
    std::string frame(const std::vector<SDL_Event> &events = {}, std::uint64_t delta_ns = 0) {
        for (const SDL_Event &event : events) {
            input.handle_event(event);
        }
        cogs::input::InputFrame batch;
        input.end_frame(batch);
        runtime.queue_input(batch);
        runtime.frame(delta_ns);
        return std::get<std::string>(call("take"));
    }
};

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
    CHECK(setup.id == "scripted-fixture");
    CHECK(setup.title == "Scripted fixture");
    CHECK(setup.design_size.x == 64.0f);
    CHECK(setup.tick_rate == 30);
    cogs::input::ActionMap map = fixture.runtime.action_map();
    CHECK(map.find("jump") != cogs::input::no_action);
    CHECK(map.find("bump") != cogs::input::no_action);
    CHECK(map.find("confirm") != cogs::input::no_action); // the engine's defaults stay
    CHECK(fixture.runtime.node_count() == 2);             // the frame and box start() made
}

TEST_CASE("a script keeps files in the storage folder it is given, and nowhere without one") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
local early = pcall(native.storage_read, "slot.json")
native.app_configure("storage-test", "", 1, 1, 0)
native.app_start(function() end, function() return "" end)
return {
    early = function() return early end,
    write = function(name, text) return native.storage_write(name, text) end,
    read = function(name) return native.storage_read(name) end,
    readBackup = function(name) return native.storage_read_backup(name) end,
    quarantine = function(name) return native.storage_quarantine(name) end,
    remove = function(name) return native.storage_remove(name) end,
    list = function(folder) return table.concat(native.storage_list(folder), " ") end,
    checksum = function(text) return native.storage_checksum(text) end,
}
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntimeOptions options;
    options.storage_dir = std::string(COGS_TEST_STORAGE_DIR) + "/runtime";
    GameRuntime runtime(assets, audio, options);
    REQUIRE(runtime.load(script, "storage.lua"));
    auto call = [](GameRuntime &target, std::string_view function,
                   std::vector<ScriptValue> arguments) {
        ScriptResult result = target.script().call(function, arguments);
        REQUIRE(result.ok());
        return result.value;
    };
    const ScriptValue name = std::string("slot.json");
    CHECK(call(runtime, "early", {}) == ScriptValue{false}); // before startGame names the game
    call(runtime, "remove", {name});                         // left by an earlier run
    CHECK(call(runtime, "read", {name}) == ScriptValue{});
    CHECK(call(runtime, "write", {name, std::string("one")}) == ScriptValue{true});
    CHECK(call(runtime, "write", {name, std::string("two")}) == ScriptValue{true});
    CHECK(call(runtime, "read", {name}) == ScriptValue{std::string("two")});
    CHECK(call(runtime, "readBackup", {name}) == ScriptValue{std::string("one")});
    CHECK(call(runtime, "quarantine", {name}) == ScriptValue{true});
    CHECK(call(runtime, "read", {name}) == ScriptValue{});
    CHECK(call(runtime, "checksum", {std::string("a")}) ==
          ScriptValue{std::string("af63dc4c8601ec8c")});
    for (const char *file : {"notes/b.json", "notes/a.json"}) {
        CHECK(call(runtime, "write", {std::string(file), std::string("1")}) == ScriptValue{true});
    }
    CHECK(call(runtime, "list", {std::string("notes")}) ==
          ScriptValue{std::string("notes/a.json notes/b.json")});
    std::vector<ScriptValue> bad_folder = {std::string("../notes")};
    CHECK_FALSE(runtime.script().call("list", bad_folder).ok());
    std::vector<ScriptValue> bad_name = {std::string("../slot.json")};
    CHECK_FALSE(runtime.script().call("read", bad_name).ok());

    GameRuntime homeless(assets, audio);
    REQUIRE(homeless.load(script, "storage.lua"));
    CHECK(call(homeless, "write", {name, std::string("one")}) == ScriptValue{false});
    CHECK(call(homeless, "read", {name}) == ScriptValue{});
    CHECK(call(homeless, "list", {std::string("notes")}) == ScriptValue{std::string()});
}

TEST_CASE("a script is asked for a report, and one it cannot give does not hold the game") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
native.app_configure("report-test", "", 1, 1, 0)
native.app_start(function() end, function() return "" end, nil, nil, function(reason, what, message, traceback)
    if reason == "broken" then error("broken on purpose") end
    if reason == "unwritten" then return nil end
    native.storage_write("reports/one.json", table.concat({reason, what, message, traceback}, "|"))
    return "reports/one.json"
end)
return { read = function() return native.storage_read("reports/one.json") end }
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntimeOptions options;
    options.storage_dir = std::string(COGS_TEST_STORAGE_DIR) + "/runtime_report";
    options.pause_on_error = true;
    GameRuntime runtime(assets, audio, options);
    CHECK_FALSE(runtime.save_report("early")); // before a script has started
    REQUIRE(runtime.load(script, "report.lua"));
    const auto written = [&runtime] { return runtime.script().call("read", {}).value; };

    const auto saved = runtime.save_report("asked");
    REQUIRE(saved);
    CHECK(saved->name == "reports/one.json");
    CHECK(saved->path == options.storage_dir + "/reports/one.json");
    CHECK(written() == ScriptValue{std::string("asked")});
    const cogs::script::ScriptError error{"frame", "it broke", "line 3"};
    CHECK(runtime.save_report("panel", &error));
    CHECK(written() == ScriptValue{std::string("panel|frame|it broke|line 3")});

    CHECK_FALSE(runtime.save_report("unwritten"));
    CHECK(runtime.error_count() == 0);
    CHECK_FALSE(runtime.save_report("broken"));
    CHECK(runtime.error_count() == 1);
    runtime.frame(0);
    CHECK_FALSE(runtime.held_by_error());
    CHECK(runtime.recovery_rungs().empty());
}

TEST_CASE("at the last rung a report is saved, from the black box when the script's writer fails") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
native.app_configure("last-rung", "", 1, 1, 0, "1.2.0", 3)
native.black_box_begin("5", 3, false)
native.black_box_action('{"action":{"type":"add"},"playTime":0.5}', false)
native.black_box_snapshot('{"count":0}', 0, 0)
local writes = true
native.app_start(function() native.report_error("frame", "it broke", "line 3") end,
    function() return "" end, nil, nil, function(reason, what, message)
        if not writes then error("the writer broke too") end
        native.storage_write("reports/script.json", reason .. "|" .. what .. "|" .. message)
        return "reports/script.json"
    end)
return { breakWriter = function() writes = false end }
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    cogs::LogTail log_tail;
    log_tail.add("the line before");
    GameRuntimeOptions options;
    options.storage_dir = std::string(COGS_TEST_STORAGE_DIR) + "/runtime_last_rung";
    options.log_tail = &log_tail;
    cogs::storage::Storage files(options.storage_dir);
    for (const std::string &name : files.list("reports")) {
        files.remove(name);
    }
    bool writer_breaks = false;
    SUBCASE("the script writes it") {}
    SUBCASE("the engine writes it") { writer_breaks = true; }
    SUBCASE("none is saved where the error was shown") { options.pause_on_error = true; }

    GameRuntime runtime(assets, audio, options);
    REQUIRE(runtime.load(script, "last_rung.lua"));
    if (writer_breaks) {
        runtime.script().call("breakWriter", {});
    }
    for (int frame = 0; frame < 5; ++frame) {
        CHECK_FALSE(runtime.final_report());
        runtime.frame(tick_ns);
        runtime.resume_from_error();
    }
    CHECK(runtime.failed());
    if (options.pause_on_error) {
        CHECK_FALSE(runtime.final_report());
        CHECK(files.list("reports").empty());
        return;
    }
    REQUIRE(runtime.final_report());
    CHECK(files.list("reports") == std::vector<std::string>{runtime.final_report()->name});
    const std::string text = files.read(runtime.final_report()->name).value_or("");
    if (!writer_breaks) {
        CHECK(text == "gave-up|frame|it broke");
        return;
    }
    // the error that led here, not the writer's own
    CHECK(contains(text, R"("error":{"message":"it broke","traceback":"line 3","what":"frame"})"));
    CHECK(contains(text, R"("log":["the line before"],"reason":"gave-up")"));
    CHECK(contains(text, R"("replay":{"actions":[{"action":{"type":"add"},"playTime":0.5}])"));
    CHECK(contains(text, R"("gameId":"last-rung")"));
}

TEST_CASE("a script is told once of the report of the last run's crash") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
native.app_configure("crashed", "", 1, 1, 0)
native.app_start(function() end, function() return "" end)
return { report = function() return native.app_crash_report() end }
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntimeOptions options;
    options.storage_dir = std::string(COGS_TEST_STORAGE_DIR) + "/runtime_crash";
    REQUIRE(SDL_CreateDirectory(options.storage_dir.c_str()));
    const std::string pending = options.storage_dir + "/crash.pending";
    cogs::game::BlackBox box;
    box.begin("7", 2, false);
    box.set_snapshot("{}", 0, 0);
    cogs::game::CrashRecord record(box, nullptr);
    record.prepare({}, "abc");
    {
        const cogs::crash::PathText path = cogs::crash::path_text(pending);
        cogs::crash::File file(path);
        cogs::game::CrashRecord::write(&record, file, "abort");
    }
    GameRuntime runtime(assets, audio, options);
    REQUIRE(runtime.load(script, "crashed.lua"));
    const ScriptValue named = runtime.script().call("report", {}).value;
    REQUIRE(std::holds_alternative<std::string>(named));
    CHECK(contains(std::get<std::string>(named), "reports/"));
    CHECK(runtime.script().call("report", {}).value == ScriptValue{});

    GameRuntime next(assets, audio, options);
    REQUIRE(next.load(script, "crashed.lua"));
    CHECK(next.script().call("report", {}).value == ScriptValue{});
}

TEST_CASE("a script writes its files as the app goes to the background and when it closes") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
local flushes = 0
native.app_configure("flush-test", "", 1, 1, 0)
native.app_start(function() end, function() return "" end, function()
    flushes = flushes + 1
    if flushes == 3 then error("broken on purpose") end
end)
return { flushes = function() return flushes end }
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntime runtime(assets, audio);
    runtime.flush_files(); // before a script has started
    REQUIRE(runtime.load(script, "flush.lua"));
    auto flushes = [&runtime] {
        return std::get<std::int64_t>(runtime.script().call("flushes", {}).value);
    };
    runtime.set_backgrounded(true); // at once, with no frame
    CHECK(flushes() == 1);
    runtime.set_backgrounded(true);
    runtime.set_backgrounded(false);
    CHECK(flushes() == 1);
    runtime.flush_files();
    CHECK(flushes() == 2);
    CHECK(runtime.error_count() == 0);
    runtime.flush_files();
    CHECK(runtime.error_count() == 1);
}

TEST_CASE("a script sets the volume and fullscreen and asks what the platform supports") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
native.app_configure("platform-test", "", 1, 1, 0)
native.app_start(function() end, function() return "" end)
native.audio_set_master_volume(0.5)
native.app_set_fullscreen(false)
native.app_set_fullscreen(true)
return {
    supports = function(feature) return native.app_supports(feature) end,
    version = function() return native.app_engine_version() end,
    time = function() return native.app_wall_time() end,
}
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntimeOptions options;
    options.supports_fullscreen = true;
    GameRuntime runtime(assets, audio, options);
    REQUIRE(runtime.load(script, "platform.lua"));
    CHECK(audio.master_volume() == 0.5f);
    CHECK(runtime.take_fullscreen_request() == std::optional<bool>(true));
    CHECK(runtime.take_fullscreen_request() == std::nullopt);

    auto call = [&runtime](std::string_view function, std::vector<ScriptValue> arguments = {}) {
        return runtime.script().call(function, arguments);
    };
    CHECK(call("supports", {std::string("fullscreen")}).value == ScriptValue{true});
    CHECK(call("supports", {std::string("quit")}).value == ScriptValue{false});
    CHECK_FALSE(call("supports", {std::string("flight")}).ok());
    CHECK(call("version").value == ScriptValue{std::string(cogs::version())});
    CHECK(std::get<std::int64_t>(call("time").value) > 1'700'000'000); // late 2023
}

TEST_CASE("a script can name the build it runs in, itself included") {
    constexpr std::string_view script = R"lua(
local native = cogs_native
native.app_configure("build-test", "", 1, 1, 0, "1.2.0")
native.app_start(function() end, function() return "" end)
local while_loading = native.app_build_info().scriptHash
return {
    field = function(name) return native.app_build_info()[name] end,
    whileLoading = function() return while_loading end,
}
)lua";
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntime runtime(assets, audio);
    REQUIRE(runtime.load(script, "build.lua"));
    auto field = [&runtime](const char *name) {
        const std::vector<ScriptValue> arguments = {std::string(name)};
        return std::get<std::string>(runtime.script().call("field", arguments).value);
    };
    CHECK(field("engineVersion") == cogs::version());
    CHECK(field("gameVersion") == "1.2.0");
    CHECK((field("configuration") == "debug" || field("configuration") == "release"));
    CHECK(field("platform") == SDL_GetPlatform());
    CHECK(field("scriptHash") == cogs::storage::checksum(script));
    CHECK(runtime.script().call("whileLoading", {}).value == ScriptValue{field("scriptHash")});
}

TEST_CASE("a game id that cannot name a folder stops the game starting") {
    cogs::assets::Vfs vfs;
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}};
    cogs::audio::Audio audio;
    GameRuntime runtime(assets, audio);
    CHECK_FALSE(runtime.load("cogs_native.app_configure('My Game', '', 1, 1, 0)", "bad_id.lua"));
    CHECK(runtime.error_count() == 1);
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
    CHECK(runtime.failed());
    CHECK_FALSE(runtime.frame(tick_ns).called);
}

TEST_CASE("the frame batch carries ticks and input events in arrival order") {
    Fixture fixture;
    cogs::input::Input input;
    fixture.runtime.connect_input(input);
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

TEST_CASE("with pause_on_error an error holds the script until it is resumed") {
    GameRuntimeOptions options;
    options.pause_on_error = true;
    Fixture fixture(options);
    fixture.call("failNextFrame");
    fixture.runtime.frame(tick_ns);
    CHECK(fixture.runtime.held_by_error());
    CHECK(fixture.runtime.clock().paused_for(cogs::PauseReason::Debug));
    CHECK(contains(fixture.runtime.last_error()->message, "frame hook failed on purpose"));
    CHECK(fixture.runtime.recovery_rungs().empty());
    CHECK_FALSE(fixture.runtime.frame(tick_ns).called);
    CHECK(fixture.integer("frames") == 1);

    fixture.runtime.resume_from_error();
    CHECK_FALSE(fixture.runtime.held_by_error());
    CHECK_FALSE(fixture.runtime.clock().paused());
    CHECK(fixture.runtime.recovery_rungs() == std::vector<int>{1});
    CHECK(fixture.runtime.frame(tick_ns).called);
    CHECK(fixture.runtime.error_holds() == 1);
}

TEST_CASE("the clock's debug pause lifts only when neither an error nor the tools hold it") {
    GameRuntimeOptions options;
    options.pause_on_error = true;
    Fixture fixture(options);
    const auto debug_paused = [&fixture] {
        return fixture.runtime.clock().paused_for(cogs::PauseReason::Debug);
    };
    fixture.runtime.hold_for_tools(true);
    CHECK(debug_paused());
    fixture.call("failNextFrame");
    fixture.runtime.frame(tick_ns);
    REQUIRE(fixture.runtime.held_by_error());

    fixture.runtime.resume_from_error();
    CHECK_FALSE(fixture.runtime.held_by_error());
    CHECK(fixture.runtime.held_by_tools());
    CHECK(debug_paused());
    const cogs::game::FrameReport paused = fixture.runtime.frame(tick_ns * 2);
    CHECK(paused.called);
    CHECK(paused.ticks == 0);

    fixture.call("setDebugPause", {false}); // a script's debug pause is the tools' hold
    CHECK_FALSE(fixture.runtime.held_by_tools());
    CHECK_FALSE(debug_paused());

    fixture.call("setDebugPause", {true});
    CHECK(fixture.runtime.held_by_tools());
    fixture.call("failNextFrame");
    fixture.runtime.frame(tick_ns);
    fixture.call("setDebugPause", {false});
    CHECK(fixture.runtime.held_by_error());
    CHECK(debug_paused());
    fixture.runtime.resume_from_error();
    CHECK_FALSE(debug_paused());
}

TEST_CASE("errors on every frame climb the ladder until the script is given up") {
    Fixture fixture;
    for (int frame = 0; frame < 5; ++frame) {
        CHECK_FALSE(fixture.runtime.failed());
        fixture.call("failNextFrame");
        CHECK(fixture.runtime.frame(tick_ns).called);
    }
    CHECK(fixture.runtime.recovery_rungs() == std::vector<int>{1, 2, 3, 4, 5});
    CHECK(fixture.runtime.failed());
    CHECK_FALSE(fixture.runtime.frame(tick_ns).called);
}

TEST_CASE("an action the rules reject is logged and changes nothing") {
    Fixture fixture;
    LogCapture log;
    CHECK_FALSE(std::get<bool>(fixture.call("refuse")));
    CHECK(log.count("refuse rejected") == 1);
    CHECK(fixture.runtime.error_count() == 1);
    CHECK(fixture.runtime.last_error()->label == "game rules: refuse");
    CHECK(contains(fixture.runtime.last_error()->traceback, "scripted_app/src/counter.ts:"));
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

#if COGS_DEBUG_HOST
TEST_CASE("calls to natives are counted by group, from the start of each frame") {
    Fixture fixture;
    fixture.runtime.frame(tick_ns);
    const auto calls = [&fixture](const std::string &group) {
        return fixture.runtime.native_calls().at(group);
    };
    const std::uint32_t before = calls("node");
    fixture.call("makeTree"); // ten nodes, each created and placed
    CHECK(calls("node") >= before + 10);
    const std::uint32_t assets = calls("asset");
    fixture.call("loadAndRelease");
    CHECK(calls("asset") > assets);
    fixture.runtime.resume_from_error(); // does nothing, so counts nothing
    fixture.runtime.frame(tick_ns);
    CHECK(calls("asset") == 0);
}
#endif

TEST_CASE("the script reports its scene stack for the exit summary") {
    Fixture fixture;
    CHECK(fixture.runtime.scene_stack().empty());
    fixture.call("reportScenes");
    CHECK(fixture.runtime.scene_stack() == std::vector<std::string>{"title", "play \"one\""});
}

TEST_CASE("a press the UI takes drives no action and is no pointer event") {
    UiFixture fixture;
    CHECK(fixture.frame({mouse_button_event(SDL_BUTTON_LEFT, true, 15, 15),
                         mouse_motion_event(25, 15), mouse_motion_event(200, 200)}) ==
          "uiEnter button\nuiPress button 0 15,15\nuiLeave button\nuiDragStart button");
    CHECK(fixture.frame({mouse_button_event(SDL_BUTTON_LEFT, false, 200, 200)}) ==
          "uiDragEnd button\nuiRelease button");
    CHECK(fixture.frame({mouse_button_event(SDL_BUTTON_RIGHT, true, 15, 15),
                         mouse_button_event(SDL_BUTTON_RIGHT, false, 15, 15)}).empty());

    SDL_Event finger{};
    finger.type = SDL_EVENT_FINGER_DOWN;
    finger.tfinger.touchID = 7;
    finger.tfinger.fingerID = 1;
    finger.tfinger.x = 15.0f / 1280.0f;
    finger.tfinger.y = 15.0f / 720.0f;
    CHECK(fixture.frame({finger}) == "inputDevice touch\nuiPress button 1 15,15");
    finger.type = SDL_EVENT_FINGER_UP;
    CHECK(fixture.frame({finger}) == "uiRelease button\nuiClick button");
}

TEST_CASE("a press the UI does not take reaches the script as it did without one") {
    UiFixture fixture;
    CHECK(fixture.frame({mouse_button_event(SDL_BUTTON_LEFT, true, 200, 200),
                         mouse_motion_event(15, 15)}) ==
          "pointerDown 0 200,200\nactionPressed pointer_press\nactionPressed fire\n"
          "pointerMove 0 15,15\nactionPressed pointer_drag\nactionPressed pull");
    CHECK(contains(fixture.frame({mouse_button_event(SDL_BUTTON_LEFT, false, 200, 200)}),
                   "actionReleased fire"));
}

TEST_CASE("the ui actions become events for the focused node while their context is active") {
    UiFixture fixture;
    CHECK(fixture.frame({key_event(SDL_SCANCODE_DOWN, true)}).empty());
    fixture.input.handle_event(key_event(SDL_SCANCODE_DOWN, false));
    const std::string_view contexts[] = {"ui"};
    fixture.input.set_active_contexts(contexts);
    CHECK(std::get<bool>(fixture.call("focus")));
    CHECK(fixture.frame({key_event(SDL_SCANCODE_DOWN, true)}) ==
          "uiFocus button\nuiNav button down");
    CHECK(std::get<std::string>(fixture.call("focusState")) == "button true");
    CHECK(fixture.frame({}, 410'000'000) == "uiNav button down");
    fixture.input.set_active_contexts({}); // lets the key go without an event
    CHECK(fixture.frame({}, 410'000'000).empty());
    fixture.input.handle_event(key_event(SDL_SCANCODE_DOWN, false));
    fixture.input.set_active_contexts(contexts);
    // Space is also the game's own action, in the context that is always active
    CHECK(fixture.frame({key_event(SDL_SCANCODE_SPACE, true)}) ==
          "actionPressed confirm\nactionPressed accept\nuiConfirm button");
    CHECK(fixture.frame({key_event(SDL_SCANCODE_ESCAPE, true)}) ==
          "actionPressed quit\nuiCancel button");
    fixture.frame({mouse_motion_event(300, 300)});
    CHECK(std::get<std::string>(fixture.call("focusState")) == "button false");
}

TEST_CASE("a script moves the focus and hears of it on the next frame") {
    UiFixture fixture;
    CHECK(std::get<bool>(fixture.call("move", {std::string("down")})));
    CHECK_FALSE(std::get<bool>(fixture.call("move", {std::string("down")})));
    CHECK(std::get<bool>(fixture.call("unfocus")));
    CHECK(fixture.frame() == "uiFocus button\nuiBlur button");
    fixture.call("focus");
    fixture.call("inert", {true});
    CHECK(fixture.frame() == "uiFocus button\nuiBlur button");
    fixture.call("inert", {false});
    CHECK(std::get<std::string>(fixture.call("scopeState")) == "0");
    fixture.call("scope", {true});
    CHECK(std::get<std::string>(fixture.call("scopeState")) == "button");
    CHECK(fixture.frame({mouse_button_event(SDL_BUTTON_LEFT, true, 200, 200)}) ==
          "uiOutside button");
    fixture.call("focus");
    fixture.frame();
    fixture.call("destroy");
    CHECK(fixture.frame().empty());
    CHECK(std::get<std::string>(fixture.call("focusState")) == "0 false");
}

TEST_CASE("a game cannot bind the engine's ui actions") {
    UiFixture fixture;
    LogCapture log;
    CHECK_FALSE(fixture.runtime.load(
        "cogs_native.input_set_bindings({{action='ui.up', context='play', source='W'}})", "a.lua"));
    CHECK_FALSE(fixture.runtime.load(
        "cogs_native.input_set_bindings({{action='jump', context='ui', source='W'}})", "b.lua"));
    CHECK(log.count("names the engine's own actions") >= 2);
}

TEST_CASE("a script replaces its bindings and contexts while it runs") {
    UiFixture fixture;
    fixture.call("rebind", {std::string("W")});
    CHECK(fixture.input.action_map().find("accept") == cogs::input::no_action);
    CHECK(fixture.frame({key_event(SDL_SCANCODE_W, true), key_event(SDL_SCANCODE_W, false)})
              .empty()); // its context is not active
    fixture.call("contexts", {std::string("play")});
    CHECK(fixture.frame({key_event(SDL_SCANCODE_W, true)}) == "actionPressed jump");
    CHECK(std::get<bool>(fixture.call("held", {std::string("jump")})));
    fixture.call("rebind", {std::string("E")}); // the context stays active
    CHECK_FALSE(std::get<bool>(fixture.call("held", {std::string("jump")})));
    CHECK(fixture.frame({key_event(SDL_SCANCODE_W, false), key_event(SDL_SCANCODE_E, true)}) ==
          "actionPressed jump");
    ScriptResult bad = fixture.runtime.script().call(
        "rebind", std::vector<ScriptValue>{std::string("No such key")});
    CHECK_FALSE(bad.ok());
    CHECK(fixture.frame({key_event(SDL_SCANCODE_E, false)}) == "actionReleased jump");
}

TEST_CASE("a script captures a binding, and reads labels and the device in use") {
    UiFixture fixture;
    CHECK(std::get<std::string>(fixture.call("device")) == "keyboard");
    fixture.call("capture", {std::string("controller")});
    CHECK(fixture.frame(
              {key_event(SDL_SCANCODE_SPACE, true), key_event(SDL_SCANCODE_SPACE, false)}) ==
          "actionPressed confirm\nactionPressed accept\nactionReleased confirm\n"
          "actionReleased accept");
    SDL_Event press{};
    press.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    press.gbutton.which = 9;
    press.gbutton.button = SDL_GAMEPAD_BUTTON_NORTH;
    press.gbutton.down = true;
    CHECK(fixture.frame({press}) ==
          "gamepadConnected\ninputDevice controller\ninputCaptured pad:north");
    CHECK(std::get<std::string>(fixture.call("device")) == "controller");
    CHECK(std::get<std::string>(fixture.call("label", {std::string("pad:north")})) == "Y");
    SDL_Event unplugged{};
    unplugged.type = SDL_EVENT_GAMEPAD_REMOVED;
    unplugged.gdevice.which = 9;
    CHECK(fixture.frame({unplugged}) == "gamepadDisconnected");
    fixture.call("capture", {std::string("any")});
    fixture.call("cancelCapture");
    CHECK(fixture.frame({key_event(SDL_SCANCODE_X, true)}) == "inputDevice keyboard");
}

TEST_CASE("a script that fails to load leaves the connected input as it was") {
    UiFixture fixture;
    GameRuntime other(fixture.assets, fixture.audio);
    other.connect_input(fixture.input);
    LogCapture log;
    CHECK_FALSE(other.load("cogs_native.input_set_bindings({})\nerror('broken')", "broken.lua"));
    CHECK(fixture.input.action_map().find("accept") != cogs::input::no_action);
}
