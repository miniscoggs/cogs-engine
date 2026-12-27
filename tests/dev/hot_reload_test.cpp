// Hot reload with no window: versions of the fixture game in tests/fixtures/reload are copied over
// one bundle path in turn, and HotReload swaps the running GameRuntime for each. Then the same game
// saved and resumed by a runtime of its own, as in a later run of the app.

#include "cogs/assets/assets.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/memory.h"
#include "cogs/dev/hot_reload.h"
#include "cogs/dev/resume.h"
#include "cogs/game/game_runtime.h"

#include <SDL3/SDL_log.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using cogs::dev::HotReload;
using cogs::dev::ReloadResult;
using cogs::game::GameRuntime;
using cogs::script::ScriptResult;
using cogs::script::ScriptValue;

namespace {

constexpr std::uint64_t frame_ns = 1'000'000'000 / 30 + 1; // one tick of the fixture's 30
constexpr std::uint64_t settle_ns = 100;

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

// Counts SDL log lines containing some text while alive.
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

std::filesystem::path built_bundle(std::string_view version) {
    std::string name = "reload_" + std::string(version);
    return std::filesystem::path(COGS_TEST_RELOAD_DIR) / name / (name + ".lua");
}

// A game running from a bundle path the test rewrites, with a HotReload watching it.
struct ReloadFixture {
    std::filesystem::path directory =
        std::filesystem::path(COGS_TEST_BUILD_DIR) / "hot_reload_test";
    std::string bundle_path = (directory / "game.lua").string();
    cogs::assets::Vfs vfs{{0}}; // no threads, as the tests count frames without waiting
    CpuTextureLoader loader;
    cogs::assets::Assets assets{vfs, loader, {0}}; // decoded inside pump()
    cogs::audio::Audio audio;
    std::unique_ptr<GameRuntime> runtime;
    std::unique_ptr<HotReload> reload;
    std::uint64_t now_ns = 0;

    explicit ReloadFixture(const cogs::game::GameRuntimeOptions &options = {}) {
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        std::filesystem::remove_all(directory);
        std::filesystem::create_directories(directory);
        install("v1");
        runtime = std::make_unique<GameRuntime>(assets, audio, options);
        REQUIRE(runtime->load_file(bundle_path));
        reload = std::make_unique<HotReload>(assets, audio, bundle_path,
                                             cogs::dev::HotReloadOptions{0, settle_ns});
        // the first stack fades in once its texture has loaded
        for (int frame = 0; frame < 30; ++frame) {
            run_frame();
        }
        REQUIRE(text("scenes") == "play");
    }

    ~ReloadFixture() {
        reload.reset();
        runtime.reset();
    }

    void install(std::string_view version) {
        std::filesystem::path bundle = built_bundle(version);
        auto options = std::filesystem::copy_options::overwrite_existing;
        REQUIRE(std::filesystem::copy_file(bundle, bundle_path, options));
        std::filesystem::path map = bundle;
        map += ".map";
        REQUIRE(std::filesystem::copy_file(map, bundle_path + ".map", options));
    }

    void write_bundle(std::string_view text) {
        std::ofstream(bundle_path, std::ios::binary | std::ios::trunc) << text;
    }

    void run_frame() {
        assets.pump();
        runtime->frame(frame_ns);
        now_ns += frame_ns;
    }

    // Polls once to see the change, then again once it has settled.
    ReloadResult settle() {
        CHECK(reload->update(runtime, now_ns) == ReloadResult::Unchanged);
        now_ns += settle_ns;
        return reload->update(runtime, now_ns);
    }

    ScriptValue call(std::string_view function, std::vector<ScriptValue> arguments = {}) {
        ScriptResult result = runtime->script().call(function, arguments);
        INFO((result.error ? result.error->message : ""));
        REQUIRE(result.ok());
        return result.value;
    }
    std::int64_t integer(std::string_view function) {
        return std::get<std::int64_t>(call(function));
    }
    std::string text(std::string_view function) { return std::get<std::string>(call(function)); }
    void add(std::int64_t amount) { CHECK(std::get<bool>(call("add", {amount}))); }
};

std::uint64_t script_bytes() {
    return cogs::memory::stats()[cogs::MemCategory::scripts].current_bytes;
}

} // namespace

TEST_CASE("a hot reload keeps the game's state and rebuilds the view from the new code") {
    ReloadFixture fixture;
    fixture.add(2);
    fixture.add(3);
    fixture.runtime->clock().pause(cogs::PauseReason::Tactical);
    std::int64_t ticks = fixture.integer("ticks");
    std::uint64_t play_time = fixture.runtime->clock().play_time_ns();
    CHECK(fixture.integer("version") == 1);
    CHECK(fixture.integer("visits") == 1);
    CHECK(fixture.runtime->node_count() == 5); // the scene's world and screen nodes, 3 sprites
    std::size_t loaded = fixture.assets.loaded_count();
    cogs::view::DisplayMetrics metrics;
    metrics.ui_scale = 1.25f;
    fixture.runtime->tree().set_metrics(metrics);

    fixture.install("v2");
    GameRuntime *old_runtime = fixture.runtime.get();
    REQUIRE(fixture.settle() == ReloadResult::Reloaded);
    CHECK(fixture.runtime.get() != old_runtime);
    CHECK(fixture.integer("version") == 2);
    CHECK(fixture.integer("count") == 5);
    CHECK(fixture.integer("ticks") == ticks);
    CHECK(fixture.integer("visits") == 2); // the view memory came across
    // rebuilt at once with no fade, from the texture that never unloaded
    CHECK(fixture.text("scenes") == "play");
    CHECK(fixture.runtime->node_count() == 6);
    CHECK(fixture.assets.loaded_count() == loaded);
    CHECK(fixture.runtime->clock().paused_for(cogs::PauseReason::Tactical));
    CHECK(fixture.runtime->clock().play_time_ns() == play_time);
    CHECK(fixture.runtime->setup().title == "Reload fixture v2");
    CHECK(fixture.runtime->tree().metrics() == metrics); // the player's UI scale among them

    fixture.run_frame(); // the next update releases the assets held across the swap
    CHECK(fixture.reload->update(fixture.runtime, fixture.now_ns) == ReloadResult::Unchanged);
    CHECK(fixture.assets.loaded_count() == loaded);
    fixture.add(1);
    CHECK(fixture.integer("count") == 6);
    CHECK(fixture.runtime->error_count() == 0);
}

TEST_CASE("a bundle that fails to load is ignored until a fixed one arrives") {
    ReloadFixture fixture;
    fixture.add(4);
    LogCapture log;
    fixture.write_bundle("this is not Lua (");
    GameRuntime *old_runtime = fixture.runtime.get();
    CHECK(fixture.settle() == ReloadResult::Failed);
    CHECK(log.count("did not load; the old version keeps running") == 1);
    CHECK(fixture.reload->failure().label == "hot reload: load game.lua");
    CHECK_FALSE(fixture.reload->failure().message.empty());
    CHECK(fixture.runtime->error_count() == 0);
    CHECK(fixture.runtime.get() == old_runtime);
    CHECK(fixture.integer("version") == 1);
    CHECK(fixture.runtime->node_count() == 5);

    // not retried while the file stays as it is
    fixture.run_frame();
    fixture.now_ns += settle_ns * 10;
    CHECK(fixture.reload->update(fixture.runtime, fixture.now_ns) == ReloadResult::Unchanged);
    CHECK(log.count("did not load") == 1);

    fixture.install("v2");
    REQUIRE(fixture.settle() == ReloadResult::Reloaded);
    CHECK(fixture.integer("version") == 2);
    CHECK(fixture.integer("count") == 4);
    CHECK(fixture.reload->reload_count() == 1);
}

TEST_CASE("a hot reload ends an error's hold") {
    cogs::game::GameRuntimeOptions options;
    options.pause_on_error = true;
    ReloadFixture fixture(options);
    fixture.runtime->script().report_error({"a hook", "broken on purpose", ""});
    fixture.run_frame();
    REQUIRE(fixture.runtime->held_by_error());
    fixture.install("v2");
    REQUIRE(fixture.settle() == ReloadResult::Reloaded);
    CHECK_FALSE(fixture.runtime->held_by_error());
    CHECK_FALSE(fixture.runtime->clock().paused_for(cogs::PauseReason::Debug));
    CHECK(fixture.runtime->error_holds() == 1); // still told in the exit report
}

TEST_CASE("a hot reload keeps the tools' pause while it ends an error's hold") {
    cogs::game::GameRuntimeOptions options;
    options.pause_on_error = true;
    ReloadFixture fixture(options);
    fixture.runtime->hold_for_tools(true);
    fixture.runtime->script().report_error({"a hook", "broken on purpose", ""});
    fixture.run_frame();
    REQUIRE(fixture.runtime->held_by_error());
    fixture.install("v2");
    REQUIRE(fixture.settle() == ReloadResult::Reloaded);
    CHECK_FALSE(fixture.runtime->held_by_error());
    CHECK(fixture.runtime->held_by_tools());
    CHECK(fixture.runtime->clock().paused_for(cogs::PauseReason::Debug));
}

TEST_CASE("a change still being written is loaded only once it settles") {
    ReloadFixture fixture;
    fixture.install("v2");
    CHECK(fixture.reload->update(fixture.runtime, fixture.now_ns) == ReloadResult::Unchanged);
    fixture.write_bundle("-- half written");
    fixture.now_ns += settle_ns;
    CHECK(fixture.reload->update(fixture.runtime, fixture.now_ns) == ReloadResult::Unchanged);
    fixture.install("v2");
    REQUIRE(fixture.settle() == ReloadResult::Reloaded);
    CHECK(fixture.integer("version") == 2);
}

TEST_CASE("a stateVersion change restarts the game, or replays its log when the game asks") {
    SUBCASE("restart") {
        ReloadFixture fixture;
        fixture.add(2);
        fixture.install("v4_restart");
        REQUIRE(fixture.settle() == ReloadResult::Reloaded);
        CHECK(fixture.integer("version") == 4);
        CHECK(fixture.integer("count") == 0);
        CHECK(fixture.integer("ticks") == 0);
        CHECK(fixture.integer("visits") == 2); // the view memory is the view's, kept either way
    }
    SUBCASE("replay") {
        ReloadFixture fixture;
        fixture.add(2);
        fixture.run_frame();
        fixture.add(5);
        fixture.run_frame();
        std::int64_t ticks = fixture.integer("ticks");
        fixture.install("v3_replay");
        REQUIRE(fixture.settle() == ReloadResult::Reloaded);
        CHECK(fixture.integer("version") == 3);
        CHECK(fixture.integer("count") == 7);
        CHECK(fixture.integer("ticks") == ticks);
    }
    SUBCASE("a replay stops at the first action the new rules reject") {
        ReloadFixture fixture;
        fixture.add(1);
        fixture.run_frame();
        fixture.add(5); // the new rules reject amounts from 3 up
        fixture.run_frame();
        fixture.add(1);
        std::int64_t ticks_at_rejection = fixture.integer("ticks") - 1;
        LogCapture log;
        fixture.install("v5_rejects");
        REQUIRE(fixture.settle() == ReloadResult::Reloaded);
        CHECK(fixture.integer("version") == 5);
        CHECK(fixture.integer("count") == 1);
        CHECK(fixture.integer("ticks") == ticks_at_rejection);
        CHECK(log.count("the replay stopped where the new rules rejected it") == 1);
        CHECK(log.count("add rejected") == 1);
    }
}

TEST_CASE("fifty reloads leave script memory, nodes and assets flat") {
    ReloadFixture fixture;
    fixture.add(1);
    std::uint64_t bytes_early = 0;
    std::size_t nodes_early = 0;
    std::size_t assets_early = 0;
    for (int reload = 1; reload <= 50; ++reload) {
        fixture.install(reload % 2 == 0 ? "v1" : "v2");
        REQUIRE(fixture.settle() == ReloadResult::Reloaded);
        fixture.run_frame();
        fixture.runtime->script().collect_full();
        if (reload == 10) {
            bytes_early = script_bytes();
            nodes_early = fixture.runtime->node_count();
            assets_early = fixture.assets.loaded_count();
        }
    }
    CHECK(fixture.reload->reload_count() == 50);
    CHECK(fixture.integer("count") == 1);
    CHECK(fixture.integer("visits") == 51);
    CHECK(fixture.runtime->node_count() == nodes_early);
    CHECK(fixture.assets.loaded_count() == assets_early);
    // one Lua state's worth, give or take what the collector has not yet returned
    CHECK(script_bytes() <= bytes_early + 64 * 1024);
}

namespace {

// The reload fixture with a storage folder, empty at first, and runs that end and begin again.
struct ResumeFixture : ReloadFixture {
    std::filesystem::path file = storage_dir() / "resume.json";

    ResumeFixture() : ReloadFixture(clean_options()) {}

    static std::filesystem::path storage_dir() {
        return std::filesystem::path(COGS_TEST_BUILD_DIR) / "resume_test";
    }
    static cogs::game::GameRuntimeOptions clean_options() {
        std::filesystem::remove_all(storage_dir());
        cogs::game::GameRuntimeOptions options;
        options.storage_dir = storage_dir().string();
        return options;
    }

    // Plays to a known state and ends the run, saving it.
    void play_and_save() {
        add(5);
        runtime->clock().set_time_scale(0.5);
        runtime->hold_for_tools(true);
        REQUIRE(cogs::dev::save_resume(*runtime));
    }

    // Begins another run with a version of the game.
    void run_again(std::string_view version, bool resume = true) {
        const cogs::game::GameRuntimeOptions options = runtime->options();
        reload.reset();
        runtime.reset();
        install(version);
        runtime = std::make_unique<GameRuntime>(assets, audio, options);
        if (resume) {
            cogs::dev::resume_game(*runtime);
        }
        REQUIRE(runtime->load_file(bundle_path));
    }

    void check_fresh() {
        CHECK(integer("count") == 0);
        CHECK(integer("ticks") == 0);
        CHECK(integer("visits") <= 1); // 0 while its scene waits for its assets
        CHECK(runtime->clock().tick_count() == 0);
        CHECK(runtime->clock().time_scale() == 1.0);
        CHECK(runtime->error_count() == 0);
    }

    std::string read_file() const {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), {}};
    }
    void replace_in_file(std::string_view from, std::string_view to) {
        std::string text = read_file();
        const std::size_t found = text.find(from);
        REQUIRE(found != std::string::npos);
        text.replace(found, from.size(), to);
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    }
};

} // namespace

TEST_CASE("a resumed run carries on with the last one's game and clock, but not its pauses") {
    ResumeFixture fixture;
    fixture.play_and_save();
    const std::int64_t ticks = fixture.integer("ticks");
    const std::uint64_t clock_ticks = fixture.runtime->clock().tick_count();
    const std::uint64_t play_time = fixture.runtime->clock().play_time_ns();
    REQUIRE(ticks > 0);

    LogCapture log;
    SUBCASE("by the same script") {
        fixture.run_again("v1");
        CHECK(log.count("with a changed script") == 0);
    }
    SUBCASE("by a changed one") {
        fixture.run_again("v2");
        CHECK(fixture.integer("version") == 2);
        CHECK(log.count("with a changed script") == 1);
    }
    CHECK(log.count("cogs-dev: resumed at tick " + std::to_string(clock_ticks)) == 1);
    CHECK(fixture.integer("count") == 5);
    CHECK(fixture.integer("ticks") == ticks);
    CHECK(fixture.runtime->clock().tick_count() == clock_ticks);
    CHECK(fixture.runtime->clock().play_time_ns() == play_time);
    CHECK(fixture.runtime->clock().time_scale() == 0.5);
    CHECK_FALSE(fixture.runtime->held_by_tools());

    for (int frame = 0; frame < 30; ++frame) {
        fixture.run_frame();
    }
    CHECK(fixture.text("scenes") == "play");
    CHECK(fixture.integer("visits") == 2);
    CHECK_FALSE(fixture.runtime->clock().paused()); // its scene held it while loading
    CHECK(fixture.integer("ticks") > ticks);
}

TEST_CASE("a run that is not asked to resume starts afresh and leaves the saved one alone") {
    ResumeFixture fixture;
    fixture.play_and_save();
    const std::string saved = fixture.read_file();
    LogCapture log;
    fixture.run_again("v1", false);
    fixture.check_fresh();
    CHECK(log.count("resume") == 0);
    CHECK(fixture.read_file() == saved);
}

TEST_CASE("a resume.json that cannot be used means a fresh start, and why is logged") {
    ResumeFixture fixture;
    fixture.play_and_save();
    LogCapture log;
    std::string reason;
    std::string version = "v1";
    SUBCASE("missing") {
        std::filesystem::remove(fixture.file);
        reason = "there is no resume.json";
    }
    SUBCASE("cut short") {
        std::filesystem::resize_file(fixture.file, fixture.read_file().size() / 2);
        reason = "resume.json is not readable";
    }
    SUBCASE("empty") {
        std::filesystem::resize_file(fixture.file, 0);
        reason = "resume.json is not readable";
    }
    SUBCASE("changed") {
        fixture.replace_in_file("\"timeScale\":0.5", "\"timeScale\":0.7");
        reason = "the checksum of resume.json does not match";
    }
    SUBCASE("another game's") {
        fixture.replace_in_file("reload-fixture", "another-game");
        reason = "resume.json is of the game another-game";
    }
    SUBCASE("another stateVersion, though the game would replay it in a hot reload") {
        version = "v3_replay";
        reason = "its stateVersion is 1, the game's 2";
    }
    fixture.run_again(version);
    fixture.check_fresh();
    CHECK(log.count("cogs-dev: resume skipped: " + reason) == 1);
    CHECK(log.count("cogs-dev: resume") == 1);
}

TEST_CASE("a game that has failed does not replace the saved one") {
    ResumeFixture fixture;
    fixture.play_and_save();
    const std::string saved = fixture.read_file();
    fixture.write_bundle("this is not Lua (");
    GameRuntime broken(fixture.assets, fixture.audio, fixture.runtime->options());
    CHECK_FALSE(broken.load_file(fixture.bundle_path));
    CHECK_FALSE(cogs::dev::save_resume(broken));
    CHECK(fixture.read_file() == saved);
}
