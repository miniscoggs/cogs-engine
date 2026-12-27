#include "gpu_test_support.h"

#include "scenes/f1_smoke.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/arena.h"
#include "cogs/core/input_script.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr std::uint32_t target_width = 1280; // the playground's window
constexpr std::uint32_t target_height = 720;
constexpr double tick_seconds = 1.0 / 60.0;
constexpr std::uint64_t pump_timeout_ms = 10000;
// a background texel inside a grid cell, far from every orbit and the text
constexpr std::uint32_t empty_texel_x = 40;
constexpr std::uint32_t empty_texel_y = 120;
constexpr float cog_probe_offset = 16.0f; // inside the solid ring of every cog size, past the axle

// The f1_smoke scene on an offscreen software renderer the size of the playground's window, with
// the playground's services and no audio device.
struct SmokeScene {
    cogs::render::Renderer renderer;
    cogs::FrameArena arena{1024 * 1024};
    cogs::render::SpriteBatch sprites{arena};
    cogs::assets::Vfs vfs;
    cogs::assets::RendererTextureLoader loader{renderer};
    cogs::assets::Assets assets{vfs, loader};
    cogs::audio::Audio audio;
    cogs::input::ActionMap actions = cogs::input::default_action_map();
    cogs::input::Input input{actions};
    cogs::input::InputFrame input_frame;
    std::unique_ptr<playground::F1SmokeScene> scene;

    SmokeScene() {
        cogs::test::init_software_renderer(renderer, {0.0, 0.0, 0.0, 1.0}, target_width,
                                           target_height);
        REQUIRE(sprites.create(renderer));
        REQUIRE(vfs.mount(COGS_ENGINE_ASSETS_DIR));
        REQUIRE(vfs.mount(COGS_PROJECT_ASSETS_DIR));
        input.set_pointer_space(static_cast<float>(target_width), static_cast<float>(target_height),
                                1.0f);
        scene = std::make_unique<playground::F1SmokeScene>(
            playground::SceneServices{renderer, assets, audio, sprites, actions});
        const std::uint64_t deadline = SDL_GetTicks() + pump_timeout_ms;
        assets.pump();
        while (assets.loading_count() > 0 && SDL_GetTicks() < deadline) {
            SDL_Delay(1);
            assets.pump();
        }
        REQUIRE(assets.loading_count() == 0);
    }

    ~SmokeScene() {
        scene.reset();
        assets.release_scope(cogs::assets::AssetScope::Scene);
    }

    // one tick of whatever input has arrived since the last
    void tick() {
        input.end_frame(input_frame);
        scene->tick(input_frame, tick_seconds);
    }

    cogs::render::Image draw() {
        arena.reset();
        scene->draw(0.0);
        return cogs::test::draw_frame(
            renderer, [this](cogs::render::RenderPass &pass) { sprites.flush(pass, camera()); });
    }

    cogs::render::Camera2D camera() const { return scene->camera(target_width, target_height); }
};

std::string read_text_file(const char *path) {
    std::size_t size = 0;
    void *contents = SDL_LoadFile(path, &size);
    REQUIRE(contents != nullptr);
    std::string text(static_cast<const char *>(contents), size);
    SDL_free(contents);
    return text;
}

cogs::assets::DecodedImage read_png(const char *path) {
    const std::string file = read_text_file(path);
    cogs::assets::DecodedImage image;
    std::string error;
    REQUIRE(cogs::assets::decode_png(
        {reinterpret_cast<const std::uint8_t *>(file.data()), file.size()}, image, error));
    return image;
}

const std::uint8_t *pixel_at(const cogs::render::Image &image, cogs::render::Vec2 position) {
    const auto x = static_cast<std::uint32_t>(position.x);
    const auto y = static_cast<std::uint32_t>(position.y);
    REQUIRE(x < image.width);
    REQUIRE(y < image.height);
    return &image.pixels[(std::size_t{y} * image.width + x) * 4];
}

// the cog's brass, shaded by its layer, against the blue-grey dusk of the background
bool is_brass(const std::uint8_t *pixel) {
    return pixel[0] > 120 && pixel[0] > pixel[1] && pixel[1] > pixel[2] && pixel[0] - pixel[2] > 60;
}

std::uint32_t brass_probes_around(const cogs::render::Image &image, cogs::render::Vec2 centre) {
    std::uint32_t count = 0;
    for (cogs::render::Vec2 offset :
         {cogs::render::Vec2{cog_probe_offset, 0.0f}, cogs::render::Vec2{-cog_probe_offset, 0.0f},
          cogs::render::Vec2{0.0f, cog_probe_offset},
          cogs::render::Vec2{0.0f, -cog_probe_offset}}) {
        count += is_brass(pixel_at(image, {centre.x + offset.x, centre.y + offset.y})) ? 1 : 0;
    }
    return count;
}

} // namespace

TEST_CASE("the f1_smoke scene draws its background, text and a cog where the script points") {
    SmokeScene smoke;
    const cogs::InputScript script =
        cogs::parse_input_script(read_text_file(COGS_TEST_FIXTURES_DIR "/f1_smoke.sim"));
    REQUIRE(script.error.empty());
    const cogs::InputScriptLine *pointer = nullptr;
    for (const cogs::InputScriptLine &line : script.lines) {
        if (line.kind == cogs::InputScriptLine::Kind::Pointer) {
            pointer = &line;
        }
    }
    REQUIRE(pointer != nullptr);
    const cogs::render::Vec2 pointer_pixel = {static_cast<float>(pointer->x) + 0.5f,
                                              static_cast<float>(pointer->y) + 0.5f};

    smoke.tick();
    const cogs::render::Image before = smoke.draw();
    CHECK(brass_probes_around(before, pointer_pixel) == 0); // the script must move a cog there

    // the script, one tick per frame, as the playground runs it
    std::size_t next_line = 0;
    for (std::uint64_t frame = 0; next_line < script.lines.size(); ++frame) {
        for (; next_line < script.lines.size() && script.lines[next_line].frame <= frame;
             ++next_line) {
            std::vector<SDL_Event> events;
            std::string error;
            REQUIRE(cogs::append_script_events(script.lines[next_line], smoke.actions, {},
                                               events, error));
            for (const SDL_Event &event : events) {
                smoke.input.handle_event(event);
            }
        }
        smoke.tick();
    }
    CHECK(smoke.scene->stats().confirms == 1);
    CHECK(smoke.scene->stats().voices_played == 0); // no audio device
    CHECK(smoke.scene->stats().pointer_moves == 1);
    const cogs::render::Image image = smoke.draw();
    CHECK(smoke.renderer.frame_stats().draw_calls == 3);

    { // the background shows at an empty pixel
        const cogs::assets::DecodedImage background =
            read_png(COGS_PROJECT_ASSETS_DIR "/sprites/background.png");
        const cogs::render::Vec2 world = {
            (static_cast<float>(empty_texel_x) + 0.5f) / static_cast<float>(background.width) *
                    playground::F1SmokeScene::scene_width -
                playground::F1SmokeScene::scene_width * 0.5f,
            (static_cast<float>(empty_texel_y) + 0.5f) / static_cast<float>(background.height) *
                    playground::F1SmokeScene::scene_height -
                playground::F1SmokeScene::scene_height * 0.5f};
        const cogs::render::Vec2 screen = smoke.camera().world_to_screen(world);
        const std::uint8_t *texel =
            &background.pixels[(std::size_t{empty_texel_y} * background.width + empty_texel_x) * 4];
        cogs::test::check_pixel(image, static_cast<std::uint32_t>(screen.x),
                                static_cast<std::uint32_t>(screen.y),
                                {texel[0] / 255.0, texel[1] / 255.0, texel[2] / 255.0, 1.0});
    }

    { // the tick line covers part of its text box
        const playground::F1SmokeScene::TextBox &box = smoke.scene->text_box();
        REQUIRE(box.size.x > 0.0f);
        const cogs::render::Vec2 min = smoke.camera().world_to_screen(box.position);
        const cogs::render::Vec2 max = smoke.camera().world_to_screen(
            {box.position.x + box.size.x, box.position.y + box.size.y});
        std::uint32_t box_pixels = 0;
        std::uint32_t text_pixels = 0; // near white, well above the dusk background
        for (auto y = static_cast<std::uint32_t>(min.y); y < static_cast<std::uint32_t>(max.y);
             ++y) {
            for (auto x = static_cast<std::uint32_t>(min.x); x < static_cast<std::uint32_t>(max.x);
                 ++x) {
                const std::uint8_t *pixel =
                    pixel_at(image, {static_cast<float>(x), static_cast<float>(y)});
                ++box_pixels;
                text_pixels += pixel[0] > 160 && pixel[1] > 160 && pixel[2] > 160 ? 1 : 0;
            }
        }
        const double coverage = static_cast<double>(text_pixels) / static_cast<double>(box_pixels);
        CAPTURE(coverage);
        CHECK(coverage > 0.08);
        CHECK(coverage < 0.6);
    }

    CHECK(brass_probes_around(image, pointer_pixel) == 4); // a cog sits where the script pointed

    cogs::test::check_no_device_errors(smoke.renderer);
}
