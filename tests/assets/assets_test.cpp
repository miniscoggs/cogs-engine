#include "cogs/assets/assets.h"
#include "cogs/core/slot_map.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <ostream> // for doctest to print a string_view
#include <string>
#include <string_view>
#include <vector>

using namespace cogs::literals;
using cogs::assets::AssetHandle;
using cogs::assets::Assets;
using cogs::assets::AssetScope;
using cogs::assets::AssetsOptions;
using cogs::assets::AssetState;
using cogs::assets::DecodedImage;
using cogs::assets::Font;
using cogs::assets::Sound;
using cogs::assets::Texture;
using cogs::assets::Vfs;

namespace {

// natively the source tree; on web the preloaded copies (tests/CMakeLists.txt)
const std::string project_assets = COGS_PROJECT_ASSETS_DIR;
const std::string fixtures = std::string(COGS_TEST_FIXTURES_DIR) + "/assets";

constexpr std::uint64_t pump_timeout_ms = 10000;

// Decodes for real and uploads nowhere, so the scope logic runs without a GPU.
class CpuTextureLoader final : public cogs::assets::TextureLoader {
  public:
    bool decode(std::span<const std::uint8_t> file, DecodedImage &image,
                std::string &error) const override {
        return cogs::assets::decode_png(file, image, error);
    }
    bool can_upload() const override { return uploads_allowed; }
    bool upload(const DecodedImage &image, Texture &texture, std::string &) override {
        ++upload_count;
        texture.width = image.width;
        texture.height = image.height;
        return true;
    }

    bool uploads_allowed = true;
    int upload_count = 0; // the placeholder's included
};

// Counts SDL log lines from the asset loader while it lives.
class AssetLogCounter {
  public:
    AssetLogCounter() {
        SDL_GetLogOutputFunction(&previous_, &previous_userdata_);
        SDL_SetLogOutputFunction(&AssetLogCounter::output, this);
    }
    ~AssetLogCounter() { SDL_SetLogOutputFunction(previous_, previous_userdata_); }
    AssetLogCounter(const AssetLogCounter &) = delete;
    AssetLogCounter &operator=(const AssetLogCounter &) = delete;

    int count = 0;

  private:
    static void SDLCALL output(void *userdata, int category, SDL_LogPriority priority,
                               const char *message) {
        auto &counter = *static_cast<AssetLogCounter *>(userdata);
        if (std::string_view(message).find("cogs: assets:") != std::string_view::npos) {
            ++counter.count;
        }
        counter.previous_(counter.previous_userdata_, category, priority, message);
    }

    SDL_LogOutputFunction previous_ = nullptr;
    void *previous_userdata_ = nullptr;
};

// A Vfs over the project's assets and the test fixtures, with the CPU loader.
struct Fixture {
    Vfs vfs;
    CpuTextureLoader loader;
    Assets assets;

    explicit Fixture(const AssetsOptions &options = {}) : assets(vfs, loader, options) {
        REQUIRE(vfs.mount(COGS_ENGINE_ASSETS_DIR));
        REQUIRE(vfs.mount(project_assets));
        REQUIRE(vfs.mount(fixtures));
    }

    // pumps as a frame loop would until nothing is loading; false if that took too long
    bool pump_until_loaded() {
        std::uint64_t deadline = SDL_GetTicks() + pump_timeout_ms;
        assets.pump();
        while (assets.loading_count() > 0 && SDL_GetTicks() < deadline) {
            SDL_Delay(1);
            assets.pump();
        }
        return assets.loading_count() == 0;
    }
};

// both run, so the threaded path natively and the inline path everywhere
const std::vector<AssetsOptions> worker_setups = {AssetsOptions{1}, AssetsOptions{0}};

} // namespace

TEST_CASE("a texture loads asynchronously and decodes to its size") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        AssetHandle<Texture> handle =
            fixture.assets.load<Texture>("sprites/quadrants"_asset, AssetScope::Global);
        CHECK(fixture.assets.state(handle) == AssetState::Loading); // even when reads are inline
        CHECK(&fixture.assets.get(handle) == &fixture.assets.get(AssetHandle<Texture>()));
        REQUIRE(fixture.pump_until_loaded());
        REQUIRE(fixture.assets.state(handle) == AssetState::Ready);
        CHECK(fixture.assets.get(handle).width == 64);
        CHECK(fixture.assets.get(handle).height == 64);
        CHECK(fixture.assets.error(handle).empty());
    }
}

TEST_CASE("the placeholder is a 2x2 magenta checker, uploaded once uploads can happen") {
    DecodedImage image = cogs::assets::placeholder_image();
    REQUIRE(image.width == 2);
    REQUIRE(image.height == 2);
    const std::vector<std::uint8_t> expected = {255, 0, 255, 255, 0,   0, 0,   255,
                                                0,   0, 0,   255, 255, 0, 255, 255};
    CHECK(std::vector<std::uint8_t>(image.pixels.begin(), image.pixels.end()) == expected);

    Fixture fixture;
    fixture.loader.uploads_allowed = false; // as on web while the device is still arriving
    AssetHandle<Texture> handle =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Global);
    for (int frame = 0; frame < 20; ++frame) {
        fixture.assets.pump();
        SDL_Delay(1);
    }
    CHECK(fixture.loader.upload_count == 0);
    CHECK(fixture.assets.state(handle) == AssetState::Loading);
    CHECK(fixture.assets.get(handle).width == 0); // no placeholder yet either

    fixture.loader.uploads_allowed = true;
    REQUIRE(fixture.pump_until_loaded());
    CHECK(fixture.assets.state(handle) == AssetState::Ready);
    CHECK(fixture.loader.upload_count == 2); // the placeholder, then the cog
    CHECK(fixture.assets.get(AssetHandle<Texture>()).width == 2);
}

TEST_CASE("loading an asset again shares it and counts a reference per load") {
    Fixture fixture;
    AssetHandle<Texture> first =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    AssetHandle<Texture> second =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    AssetHandle<Texture> global =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Global);
    CHECK(first == second);
    CHECK(first == global);
    CHECK(fixture.assets.loaded_count() == 1);
    CHECK(fixture.assets.reference_count(first, AssetScope::Scene) == 2);
    CHECK(fixture.assets.reference_count(first, AssetScope::Global) == 1);
    REQUIRE(fixture.pump_until_loaded());
    CHECK(fixture.loader.upload_count == 2); // the placeholder and one cog
}

TEST_CASE("releasing a scope unloads the assets only it held") {
    Fixture fixture;
    AssetHandle<Texture> scene =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    AssetHandle<Texture> global =
        fixture.assets.load<Texture>("sprites/background"_asset, AssetScope::Global);
    REQUIRE(fixture.pump_until_loaded());
    REQUIRE(fixture.assets.state(scene) == AssetState::Ready);

    fixture.assets.release_scope(AssetScope::Scene);
    CHECK(fixture.assets.state(scene) == AssetState::Unloaded);
    CHECK(fixture.assets.reference_count(scene, AssetScope::Scene) == 0);
    CHECK(&fixture.assets.get(scene) == &fixture.assets.get(AssetHandle<Texture>()));
    CHECK(fixture.assets.state(global) == AssetState::Ready);
    CHECK(fixture.assets.loaded_count() == 1);

    // loading it again reads it again, under a new handle
    AssetHandle<Texture> again =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    CHECK(again != scene);
    REQUIRE(fixture.pump_until_loaded());
    CHECK(fixture.assets.state(again) == AssetState::Ready);
    CHECK(fixture.assets.state(scene) == AssetState::Unloaded);
}

TEST_CASE("an asset shared by two scopes survives releasing one of them") {
    Fixture fixture;
    AssetHandle<Texture> handle =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Global);
    REQUIRE(fixture.pump_until_loaded());

    fixture.assets.release_scope(AssetScope::Scene);
    CHECK(fixture.assets.state(handle) == AssetState::Ready);
    CHECK(fixture.assets.reference_count(handle, AssetScope::Global) == 1);
    CHECK(fixture.assets.get(handle).width == 128);

    fixture.assets.release_scope(AssetScope::Global);
    CHECK(fixture.assets.state(handle) == AssetState::Unloaded);
    CHECK(fixture.assets.loaded_count() == 0);
}

TEST_CASE("releasing an asset while it loads drops the load") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        // while its read is in flight: one pump can finish a whole load on web, so none yet
        AssetHandle<Texture> reading =
            fixture.assets.load<Texture>("sprites/background"_asset, AssetScope::Scene);
        fixture.assets.release_scope(AssetScope::Scene);
        CHECK(fixture.assets.loaded_count() == 0);

        // once decoded, while it waits to upload
        fixture.loader.uploads_allowed = false;
        AssetHandle<Texture> decoded =
            fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
        for (int frame = 0; frame < 50; ++frame) {
            SDL_Delay(1);
            fixture.assets.pump();
        }
        fixture.assets.release_scope(AssetScope::Scene);
        fixture.loader.uploads_allowed = true;
        for (int frame = 0; frame < 50; ++frame) { // lets anything still in flight be dropped
            SDL_Delay(1);
            fixture.assets.pump();
        }
        CHECK(fixture.assets.state(reading) == AssetState::Unloaded);
        CHECK(fixture.assets.state(decoded) == AssetState::Unloaded);
        CHECK(fixture.assets.loaded_count() == 0);
        CHECK(fixture.loader.upload_count == 1); // only the placeholder
    }
}

TEST_CASE("a missing file yields the placeholder and one error log") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        AssetLogCounter logs;
        AssetHandle<Texture> handle =
            fixture.assets.load<Texture>("sprites/missing"_asset, AssetScope::Scene);
        REQUIRE(fixture.pump_until_loaded());
        CHECK(fixture.assets.state(handle) == AssetState::Failed);
        CHECK(fixture.assets.error(handle).find("no file") != std::string_view::npos);
        CHECK(&fixture.assets.get(handle) == &fixture.assets.get(AssetHandle<Texture>()));
        CHECK(fixture.assets.get(handle).width == 2);
        for (int frame = 0; frame < 5; ++frame) {
            fixture.assets.pump(); // a failure is logged once, not every frame
        }
        CHECK(logs.count == 1);
        CHECK(fixture.assets.loaded_count() == 1); // failed assets stay until their scope goes
    }
}

TEST_CASE("a file that is not a PNG fails in decoding, with one error log") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        AssetLogCounter logs;
        AssetHandle<Texture> handle =
            fixture.assets.load<Texture>("not_an_image"_asset, AssetScope::Scene);
        REQUIRE(fixture.pump_until_loaded());
        CHECK(fixture.assets.state(handle) == AssetState::Failed);
        CHECK(fixture.assets.error(handle).find("decode") != std::string_view::npos);
        CHECK(fixture.assets.get(handle).width == 2);
        CHECK(logs.count == 1);
    }
}

TEST_CASE("decode_png gives top-row-first RGBA8") {
    Vfs vfs(cogs::assets::VfsOptions{0});
    REQUIRE(vfs.mount(project_assets));
    cogs::assets::ReadHandle read = vfs.read_async("sprites/quadrants.png");
    vfs.pump();
    REQUIRE(read.poll() == cogs::assets::ReadStatus::Done);
    DecodedImage image;
    std::string error;
    REQUIRE(cogs::assets::decode_png(read.bytes(), image, error));
    REQUIRE(image.pixels.size() == 64 * 64 * 4);
    auto texel = [&image](std::uint32_t x, std::uint32_t y) {
        const std::uint8_t *pixel = &image.pixels[(std::size_t{y} * image.width + x) * 4];
        return std::vector<std::uint8_t>(pixel, pixel + 4);
    };
    CHECK(texel(0, 0) == std::vector<std::uint8_t>{255, 0, 0, 255});
    CHECK(texel(63, 0) == std::vector<std::uint8_t>{0, 255, 0, 255});
    CHECK(texel(0, 63) == std::vector<std::uint8_t>{0, 0, 255, 255});
    CHECK(texel(63, 63) == std::vector<std::uint8_t>{255, 255, 255, 255});
}

TEST_CASE("a font loads its metrics and its atlas, which its scope holds too") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        AssetHandle<Font> font = fixture.assets.load<Font>("fonts/inter"_asset, AssetScope::Scene);
        CHECK(fixture.assets.state(font) == AssetState::Loading);
        CHECK(fixture.assets.get(font).metrics.empty());
        REQUIRE(fixture.pump_until_loaded());
        REQUIRE(fixture.assets.state(font) == AssetState::Ready);
        const Font &loaded = fixture.assets.get(font);
        CHECK(loaded.metrics.glyph_count() == 96);
        CHECK(fixture.assets.state(loaded.atlas) == AssetState::Ready);
        CHECK(fixture.assets.get(loaded.atlas).width == loaded.metrics.atlas_width());
        CHECK(fixture.assets.get(loaded.atlas).height == loaded.metrics.atlas_height());
        CHECK(fixture.assets.reference_count(loaded.atlas, AssetScope::Scene) == 1);
        CHECK(fixture.assets.loaded_count() == 2);

        // a second load shares both; a texture of the same id is the atlas, not a new asset
        AssetHandle<Font> again =
            fixture.assets.load<Font>("fonts/inter"_asset, AssetScope::Global);
        CHECK(again == font);
        AssetHandle<Texture> atlas =
            fixture.assets.load<Texture>("fonts/inter"_asset, AssetScope::Global);
        CHECK(atlas == fixture.assets.get(font).atlas);
        CHECK(fixture.assets.loaded_count() == 2);

        fixture.assets.release_scope(AssetScope::Scene);
        CHECK(fixture.assets.state(font) == AssetState::Ready);
        fixture.assets.release_scope(AssetScope::Global);
        CHECK(fixture.assets.state(font) == AssetState::Unloaded);
        CHECK(fixture.assets.state(atlas) == AssetState::Unloaded);
        CHECK(fixture.assets.loaded_count() == 0);
    }
}

TEST_CASE("a font fails when its JSON or its atlas cannot load") {
    Fixture fixture;
    AssetHandle<Font> missing = fixture.assets.load<Font>("fonts/missing"_asset, AssetScope::Scene);
    AssetHandle<Font> no_atlas =
        fixture.assets.load<Font>("fonts/no_atlas"_asset, AssetScope::Scene);
    REQUIRE(fixture.pump_until_loaded());
    CHECK(fixture.assets.state(missing) == AssetState::Failed);
    CHECK(fixture.assets.state(no_atlas) == AssetState::Failed);
    CHECK(fixture.assets.error(no_atlas).find("atlas") != std::string_view::npos);
    CHECK(fixture.assets.get(no_atlas).metrics.empty());
}

TEST_CASE("sounds load from a .wav or .ogg and decode on the same path as images") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        AssetLogCounter logs;
        AssetHandle<Sound> click =
            fixture.assets.load<Sound>("audio/click"_asset, AssetScope::Global);
        AssetHandle<Sound> chime =
            fixture.assets.load<Sound>("audio/confirmation_001"_asset, AssetScope::Scene);
        AssetHandle<Sound> broken =
            fixture.assets.load<Sound>("audio/broken"_asset, AssetScope::Scene);
        CHECK(fixture.assets.state(click) == AssetState::Loading);
        CHECK(fixture.assets.get(click).empty());
        REQUIRE(fixture.pump_until_loaded());
        REQUIRE(fixture.assets.state(click) == AssetState::Ready);
        CHECK(fixture.assets.get(click).frame_count() == 2880);
        REQUIRE(fixture.assets.state(chime) == AssetState::Ready);
        CHECK(fixture.assets.get(chime).frame_count() == 12782);
        CHECK(fixture.assets.state(broken) == AssetState::Failed);
        CHECK(fixture.assets.get(broken).empty());
        CHECK(logs.count == 1);
        CHECK(fixture.loader.upload_count == 1); // the placeholder; sounds upload nothing

        Sound kept = fixture.assets.get(chime);
        fixture.assets.release_scope(AssetScope::Scene);
        CHECK(fixture.assets.state(chime) == AssetState::Unloaded);
        CHECK(kept.frame_count() == 12782); // the copy keeps the samples
    }
}

TEST_CASE("each kind loads its own file when another kind's file shares the id") {
    Fixture fixture;
    // the fixtures' audio/click.txt shares the id of the engine's audio/click.wav
    AssetHandle<Sound> click = fixture.assets.load<Sound>("audio/click"_asset, AssetScope::Scene);
    // fonts/inter is a .json and a .png, neither of them a sound
    AssetHandle<Sound> font = fixture.assets.load<Sound>("fonts/inter"_asset, AssetScope::Scene);
    REQUIRE(fixture.pump_until_loaded());
    CHECK(fixture.assets.state(click) == AssetState::Ready);
    CHECK(fixture.assets.state(font) == AssetState::Failed);
    CHECK(fixture.assets.error(font).find("wav or ogg") != std::string_view::npos);
}

namespace {

// Counts stale-handle reports for the life of one test instead of logging them.
class StaleScopeCapture {
  public:
    StaleScopeCapture() { previous_ = cogs::set_stale_handle_reporter(record); }
    ~StaleScopeCapture() { cogs::set_stale_handle_reporter(previous_); }
    StaleScopeCapture(const StaleScopeCapture &) = delete;
    StaleScopeCapture &operator=(const StaleScopeCapture &) = delete;

    static inline int count = 0;

  private:
    static void record(const cogs::StaleHandleReport &) { ++count; }

    cogs::StaleHandleReporter previous_;
};

} // namespace

TEST_CASE("created scopes hold assets like the fixed ones, and releasing one ends it") {
    Fixture fixture;
    StaleScopeCapture capture;
    StaleScopeCapture::count = 0;
    const AssetScope outgoing = fixture.assets.create_scope();
    const AssetScope incoming = fixture.assets.create_scope();
    CHECK(outgoing != incoming);
    CHECK(outgoing != AssetScope::Global);
    CHECK(outgoing != AssetScope::Scene);
    CHECK(fixture.assets.has_scope(outgoing));

    // a crossfade: both scenes hold the cog, only the outgoing one the background
    AssetHandle<Texture> shared = fixture.assets.load<Texture>("sprites/cog"_asset, outgoing);
    AssetHandle<Texture> only_outgoing =
        fixture.assets.load<Texture>("sprites/background"_asset, outgoing);
    CHECK(fixture.assets.load<Texture>("sprites/cog"_asset, incoming) == shared);
    CHECK(fixture.assets.reference_count(shared, outgoing) == 1);
    CHECK(fixture.assets.reference_count(shared, incoming) == 1);
    CHECK(fixture.assets.reference_count(shared, AssetScope::Scene) == 0);
    REQUIRE(fixture.pump_until_loaded());
    const int uploads = fixture.loader.upload_count;

    CHECK(fixture.assets.release_scope(outgoing));
    CHECK_FALSE(fixture.assets.has_scope(outgoing));
    CHECK(fixture.assets.state(only_outgoing) == AssetState::Unloaded);
    CHECK(fixture.assets.state(shared) == AssetState::Ready); // kept, not read again
    CHECK(fixture.assets.reference_count(shared, incoming) == 1);
    fixture.assets.pump();
    CHECK(fixture.loader.upload_count == uploads);
    CHECK(StaleScopeCapture::count == 0);

    // the released scope is stale: nothing loads into it and it cannot be released twice
    CHECK(fixture.assets.load<Texture>("sprites/cog"_asset, outgoing).is_null());
    CHECK(fixture.assets.load<Font>("fonts/inter"_asset, outgoing).is_null());
    CHECK_FALSE(fixture.assets.release_scope(outgoing));
    CHECK(fixture.assets.progress(outgoing).total == 0);
    CHECK(fixture.assets.reference_count(shared, outgoing) == 0);
#if COGS_SLOT_MAP_DEBUG // stale handles are reported only in debug builds
    CHECK(StaleScopeCapture::count > 0);
#endif
    CHECK(fixture.assets.loaded_count() == 1);

    CHECK(fixture.assets.release_scope(incoming));
    CHECK(fixture.assets.loaded_count() == 0);
}

TEST_CASE("releasing a scope while another still loads the same asset keeps that load going") {
    for (const AssetsOptions &options : worker_setups) {
        CAPTURE(options.worker_count);
        Fixture fixture(options);
        const AssetScope first = fixture.assets.create_scope();
        const AssetScope second = fixture.assets.create_scope();
        AssetHandle<Texture> handle = fixture.assets.load<Texture>("sprites/cog"_asset, first);
        fixture.assets.load<Texture>("sprites/cog"_asset, second);
        fixture.assets.release_scope(first);
        CHECK(fixture.assets.state(handle) == AssetState::Loading);
        REQUIRE(fixture.pump_until_loaded());
        CHECK(fixture.assets.state(handle) == AssetState::Ready);
        CHECK(fixture.loader.upload_count == 2); // the placeholder and one cog
    }
}

TEST_CASE("a scope's progress counts its assets as they become ready or fail") {
    Fixture fixture;
    const AssetScope scope = fixture.assets.create_scope();
    CHECK(fixture.assets.progress(scope).total == 0);
    CHECK(fixture.assets.progress(scope).settled());

    fixture.assets.load<Texture>("sprites/cog"_asset, scope);
    fixture.assets.load<Texture>("sprites/cog"_asset, scope); // counted once
    fixture.assets.load<Texture>("sprites/missing"_asset, scope);
    fixture.assets.load<Font>("fonts/inter"_asset, scope); // the font and its atlas
    fixture.assets.load<Texture>("sprites/background"_asset, AssetScope::Global); // not in it
    cogs::assets::ScopeProgress loading = fixture.assets.progress(scope);
    CHECK(loading.total == 4);
    CHECK(loading.loading == 4);
    CHECK_FALSE(loading.settled());

    REQUIRE(fixture.pump_until_loaded());
    cogs::assets::ScopeProgress settled = fixture.assets.progress(scope);
    CHECK(settled.total == 4);
    CHECK(settled.ready == 3);
    CHECK(settled.failed == 1);
    CHECK(settled.loading == 0);
    CHECK(settled.settled());
}

TEST_CASE("the fixed scopes stay usable after release, and do not count as created") {
    Fixture fixture;
    CHECK(fixture.assets.has_scope(AssetScope::Global));
    CHECK(fixture.assets.has_scope(AssetScope::Scene));
    CHECK_FALSE(fixture.assets.has_scope(AssetScope()));
    fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    CHECK(fixture.assets.release_scope(AssetScope::Scene));
    CHECK(fixture.assets.has_scope(AssetScope::Scene));
    AssetHandle<Texture> again =
        fixture.assets.load<Texture>("sprites/cog"_asset, AssetScope::Scene);
    CHECK_FALSE(again.is_null());
    CHECK(fixture.assets.progress(AssetScope::Scene).total == 1);
}

TEST_CASE("scopes list what they hold, by path, with each asset's state and references") {
    using cogs::assets::AssetInfo;
    using cogs::assets::AssetKind;
    Fixture fixture;
    Assets &assets = fixture.assets;
    const AssetScope extra = assets.create_scope();
    CHECK(assets.scopes() == std::vector<AssetScope>{AssetScope::Global, AssetScope::Scene, extra});
    CHECK(assets.scope_assets(extra).empty());

    const AssetHandle<Texture> cog = assets.load<Texture>("Sprites/Cog"_asset, extra);
    assets.load<Texture>("sprites/cog"_asset, extra);
    assets.load<Texture>("sprites/cog"_asset, AssetScope::Global);
    const AssetHandle<Texture> missing = assets.load<Texture>("sprites/absent"_asset, extra);
    const AssetHandle<Font> font = assets.load<Font>("fonts/inter"_asset, extra);
    CHECK(assets.scope_assets(AssetScope::Global).at(0).state == AssetState::Loading);
    REQUIRE(fixture.pump_until_loaded());

    const std::vector<AssetInfo> held = assets.scope_assets(extra);
    REQUIRE(held.size() == 4);
    CHECK(held[0].path.starts_with("asset ")); // names no file, so its id in hex
    CHECK(held[0].state == AssetState::Failed);
    CHECK(held[0].error == assets.error(missing));
    CHECK(held[1].path == "fonts/inter.json");
    CHECK(held[1].kind == AssetKind::Font);
    CHECK(held[2].path == "fonts/inter.png"); // its atlas
    CHECK(held[2].kind == AssetKind::Texture);
    CHECK(held[3].path == "sprites/cog.png");
    CHECK(held[3].id == "sprites/cog"_asset);
    CHECK(held[3].state == AssetState::Ready);
    CHECK(held[3].error.empty());
    CHECK(held[3].references == 2);
    CHECK(assets.scope_assets(AssetScope::Global).at(0).references == 1);
    CHECK(assets.scope_assets(AssetScope::Scene).empty());

    CHECK(assets.path(cog) == "sprites/cog.png");
    CHECK(assets.path(font) == "fonts/inter.json");
    CHECK(assets.path(AssetHandle<Texture>()).empty());
    assets.release_scope(extra);
    CHECK(assets.scopes().size() == 2);
    CHECK(assets.path(missing).empty());
}
