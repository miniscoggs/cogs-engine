#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/app_main.h"
#include "cogs/core/memory.h"
#include "cogs/core/version.h"
#include "cogs/debug/debug_host.h"
#include "cogs/input/input.h"
#include "cogs/render/render.h"
#include "cogs/render/renderer.h"
#include "cogs/render/sprite_batch.h"
#include "cogs/render/text.h"

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

constexpr double clear_cycle_seconds = 6.0; // one trip round the colour wheel
constexpr double two_pi = 6.283185307179586;
constexpr double cog_spins_per_orbit = 3.0;

cogs::AppConfig playground_config() {
    cogs::AppConfig config;
    config.title = "Cogs playground";
    config.width = 1280;
    config.height = 720;
    config.tick_rate = 60;
    // the playground's own action, beside the engine's defaults
    config.actions.bind({"pause", cogs::input::InputSource::Key, SDL_SCANCODE_P});
    return config;
}

// tools/verify.py checks the core line's peak, which is SDL's own allocations
void print_memory_report() {
    cogs::MemoryStats stats = cogs::memory::stats();
    for (std::size_t index = 0; index < cogs::mem_category_count; ++index) {
        const cogs::CategoryStats &category = stats.categories[index];
        std::printf("playground: memory %-7s %10" PRIu64 " bytes now, %10" PRIu64 " peak (%" PRIu64
                    " allocations now, %" PRIu64 " peak)\n",
                    cogs::mem_category_name(static_cast<cogs::MemCategory>(index)),
                    category.current_bytes, category.peak_bytes, category.current_allocations,
                    category.peak_allocations);
    }
}

// A colour that moves round the hue wheel as the simulation ticks, so a frozen loop shows.
cogs::render::Color cycling_color(double seconds) {
    double phase = two_pi * seconds / clear_cycle_seconds;
    auto channel = [phase](double offset) { return 0.5 + 0.4 * std::sin(phase + offset); };
    return {channel(0.0), channel(two_pi / 3.0), channel(2.0 * two_pi / 3.0), 1.0};
}

constexpr float scene_width = 1280.0f; // world units the camera fits to the window
constexpr float scene_height = 720.0f;
constexpr std::size_t cog_count = 50;
constexpr std::int32_t cog_layers = 3;              // above the background's layer 0
constexpr std::int32_t text_layer = cog_layers + 2; // its shadow one below, over every cog
constexpr float text_size = 40.0f;                  // world units per em
constexpr cogs::render::Vec2 text_position = {-scene_width * 0.5f + 24.0f,
                                              -scene_height * 0.5f + 16.0f};
constexpr float text_shadow_offset = 2.0f;

// One cog on a circular orbit; ticks advance the angle, frames draw between the last two ticks.
struct OrbitingCog {
    std::int32_t layer = 1;
    float radius = 0.0f;
    float size = 0.0f;
    double angular_speed = 0.0; // radians per second; negative is anticlockwise
    double previous_angle = 0.0;
    double angle = 0.0;
};

std::array<OrbitingCog, cog_count> make_cogs() {
    // per layer, bottom first: rings overlap so the layers show
    constexpr std::array<float, cog_layers> radii = {180.0f, 220.0f, 260.0f};
    constexpr std::array<float, cog_layers> sizes = {56.0f, 72.0f, 88.0f};
    constexpr std::array<double, cog_layers> speeds = {0.5, -0.35, 0.2};
    std::array<OrbitingCog, cog_count> cogs;
    for (std::size_t index = 0; index < cog_count; ++index) {
        const auto ring = static_cast<std::size_t>(index % cog_layers);
        const std::size_t ring_count = (cog_count + cog_layers - 1 - ring) / cog_layers;
        OrbitingCog &cog = cogs[index];
        cog.layer = static_cast<std::int32_t>(ring) + 1;
        cog.radius = radii[ring];
        cog.size = sizes[ring];
        cog.angular_speed = speeds[ring];
        cog.angle =
            two_pi * static_cast<double>(index / cog_layers) / static_cast<double>(ring_count);
        cog.previous_angle = cog.angle;
    }
    return cogs;
}

// fits the scene to the window, letterboxed, with world 0,0 at the centre
cogs::render::Camera2D scene_camera(std::uint32_t width, std::uint32_t height) {
    cogs::render::Camera2D camera;
    camera.viewport = {static_cast<float>(width), static_cast<float>(height)};
    camera.zoom = std::min(camera.viewport.x / scene_width, camera.viewport.y / scene_height);
    return camera;
}

const char *asset_state_name(cogs::assets::AssetState state) {
    switch (state) {
    case cogs::assets::AssetState::Loading:
        return "loading";
    case cogs::assets::AssetState::Ready:
        return "ready";
    case cogs::assets::AssetState::Failed:
        return "failed";
    case cogs::assets::AssetState::Unloaded:
        break;
    }
    return "unloaded";
}

class PlaygroundApp : public cogs::App {
  public:
    PlaygroundApp() : App(playground_config()) {}

    cogs::AppResult init() override {
        std::printf("Cogs playground %s (%s)\n", cogs::version(), cogs::render::backend_name());
        const cogs::CommandLine &command_line = config().command_line;
        cogs::render::RenderOptions options;
        options.software = command_line.software;
        options.capture = !command_line.capture_path.empty();
        options.clear_color = cycling_color(0.0);
        debug_.set_visible(command_line.overlay); // F1 toggles it
        if (!renderer_.init(window(), options) || !vfs_.mount(COGS_PLAYGROUND_ASSETS_DIR)) {
            return cogs::AppResult::Failure;
        }
        using namespace cogs::literals;
        background_ = assets_.load<cogs::assets::Texture>("sprites/background"_asset,
                                                          cogs::assets::AssetScope::Global);
        cog_ = assets_.load<cogs::assets::Texture>("sprites/cog"_asset,
                                                   cogs::assets::AssetScope::Global);
        font_ =
            assets_.load<cogs::assets::Font>("fonts/inter"_asset, cogs::assets::AssetScope::Global);
        click_ = assets_.load<cogs::assets::Sound>("audio/click"_asset,
                                                   cogs::assets::AssetScope::Global);
        chime_ = assets_.load<cogs::assets::Sound>("audio/confirmation_001"_asset,
                                                   cogs::assets::AssetScope::Global);
        audio_.init(); // a machine with no playback device runs silent
        quit_action_ = action_map().find("quit");
        confirm_action_ = action_map().find("confirm");
        cancel_action_ = action_map().find("cancel");
        pause_action_ = action_map().find("pause");
        return cogs::AppResult::Continue;
    }

    cogs::AppResult event(const SDL_Event &event) override {
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            renderer_.resize(static_cast<std::uint32_t>(event.window.data1),
                             static_cast<std::uint32_t>(event.window.data2));
        }
        if (debug_.process_event(event)) {
            return cogs::AppResult::Continue;
        }
        return App::event(event);
    }

    void tick() override {
        const cogs::input::InputFrame &frame = input();
        if (frame.pressed(quit_action_)) {
            request_quit();
        }
        if (frame.pressed(confirm_action_)) {
            ++confirms_;
            play(click_);
        }
        if (frame.pressed(cancel_action_)) {
            play(chime_);
        }
        paused_ = paused_ != frame.pressed(pause_action_);
        ++ticks_;
        for (OrbitingCog &cog : cogs_) {
            cog.previous_angle = cog.angle;
            cog.angle += paused_ ? 0.0 : cog.angular_speed * tick_seconds();
        }
        for (const cogs::input::PointerEvent &event : frame.pointer_events()) {
            if (event.kind == cogs::input::PointerKind::Down) {
                move_nearest_cog(event.position);
            }
        }
    }

    void render(double alpha) override {
        ++frames_;
        assets_.pump();
        audio_.pump();
        renderer_.set_clear_color(cycling_color(static_cast<double>(ticks_) * tick_seconds()));
        if (renderer_.begin_frame()) {
            if (!scene_created_) { // begin_frame() is true only once the renderer is Ready
                sprites_.create(renderer_);
                debug_.init(window(), renderer_); // without it the playground runs on, no overlay
                scene_created_ = true;
            }
            draw_scene(alpha);
            sprites_.flush(renderer_.pass(), scene_camera(renderer_.width(), renderer_.height()));
            debug_.begin_frame(last_step());
            debug_.end_frame(renderer_.pass()); // last, over the scene
            if (debug_.panel_rect().width > 0.0f) {
                ++overlay_frames_;
            }
            renderer_.end_frame();
            ++frames_drawn_;
        }
    }

    void quit() override {
        const std::string &capture_path = config().command_line.capture_path;
        if (!capture_path.empty() &&
            cogs::render::write_png(renderer_.capture(), capture_path.c_str())) {
            std::printf("playground: wrote %s\n", capture_path.c_str());
        }
        // tools/verify.py checks the draw calls against the scene's batching
        const cogs::render::FrameStats &stats = renderer_.frame_stats();
        std::printf("playground: last frame %u draw calls, %u sprites\n", stats.draw_calls,
                    stats.sprites);
        std::printf("playground: confirm pressed %" PRIu64 " times\n", confirms_);
        // tools/verify.py expects "overlay drawn" with a panel on its --overlay run
        const cogs::debug::PanelRect panel = debug_.panel_rect();
        std::printf("playground: overlay drawn %" PRIu64 " frames, panel %.0fx%.0f\n",
                    overlay_frames_, static_cast<double>(panel.width),
                    static_cast<double>(panel.height));
        if (renderer_.error_count() != 0) {
            // tools/verify.py fails a smoke run that prints "WebGPU errors"
            std::printf("playground: %" PRIu64 " WebGPU errors\n", renderer_.error_count());
        }
        // tools/verify.py expects "texture sprites/cog ready"
        cogs::assets::AssetState cog_state = assets_.state(cog_);
        std::printf("playground: texture sprites/cog %s %ux%u\n", asset_state_name(cog_state),
                    assets_.get(cog_).width, assets_.get(cog_).height);
        // tools/verify.py expects "font fonts/inter ready"
        std::printf("playground: font fonts/inter %s, %zu glyphs\n",
                    asset_state_name(assets_.state(font_)),
                    assets_.get(font_).metrics.glyph_count());
        // tools/verify.py expects "sound audio/click ready"
        print_sound("audio/click", click_);
        print_sound("audio/confirmation_001", chime_);
        std::printf("playground: audio %s, %" PRIu64 " sounds played\n",
                    audio_.is_open() ? audio_.driver_name() : "off", sounds_played_);
        audio_.shutdown();
        assets_.release_scope(cogs::assets::AssetScope::Global);
        debug_.shutdown();
        renderer_.shutdown(); // before the host destroys the window
        double elapsed_seconds =
            static_cast<double>(clock().elapsed_ns()) / cogs::nanoseconds_per_second;
        std::printf("playground: %" PRIu64 " ticks, %" PRIu64 " frames (%" PRIu64
                    " drawn) in %.3f s\n",
                    ticks_, frames_, frames_drawn_, elapsed_seconds);
        print_memory_report(); // before the host frees the window and SDL quits
    }

  private:
    void play(cogs::assets::AssetHandle<cogs::assets::Sound> sound) {
        sounds_played_ += audio_.play(assets_.get(sound)).is_null() ? 0 : 1;
    }

    void print_sound(const char *name, cogs::assets::AssetHandle<cogs::assets::Sound> handle) {
        const cogs::assets::Sound &sound = assets_.get(handle);
        std::printf("playground: sound %s %s, %" PRIu64 " frames at %u Hz, %u channels\n", name,
                    asset_state_name(assets_.state(handle)), sound.frame_count(), sound.sample_rate,
                    sound.channels);
    }

    // puts the cog nearest the pointer under it, on the orbit through that point
    void move_nearest_cog(cogs::input::PointerPosition position) {
        cogs::render::Vec2 world = scene_camera(renderer_.width(), renderer_.height())
                                       .screen_to_world({position.x, position.y});
        OrbitingCog *nearest = nullptr;
        double nearest_distance = 0.0;
        for (OrbitingCog &cog : cogs_) {
            double delta_x = world.x - cog.radius * std::cos(cog.angle);
            double delta_y = world.y - cog.radius * std::sin(cog.angle);
            double distance = delta_x * delta_x + delta_y * delta_y;
            if (nearest == nullptr || distance < nearest_distance) {
                nearest = &cog;
                nearest_distance = distance;
            }
        }
        nearest->radius = std::hypot(world.x, world.y);
        nearest->angle = std::atan2(world.y, world.x);
        nearest->previous_angle = nearest->angle; // a jump, not a sweep across the scene
    }

    void draw_scene(double alpha) {
        cogs::render::Sprite background;
        background.size = {scene_width, scene_height};
        background.texture = &assets_.get(background_).gpu;
        sprites_.draw(background);
        const cogs::render::Texture *cog_texture = &assets_.get(cog_).gpu;
        for (const OrbitingCog &cog : cogs_) {
            const double angle = cog.previous_angle + (cog.angle - cog.previous_angle) * alpha;
            cogs::render::Sprite sprite;
            sprite.position = {cog.radius * static_cast<float>(std::cos(angle)),
                               cog.radius * static_cast<float>(std::sin(angle))};
            sprite.size = {cog.size, cog.size};
            sprite.rotation = static_cast<float>(angle * cog_spins_per_orbit);
            const double shade = 0.55 + 0.15 * cog.layer; // nearer layers are brighter
            sprite.color = {shade, shade, shade, 1.0};
            sprite.layer = cog.layer;
            sprite.texture = cog_texture;
            sprites_.draw(sprite);
        }
        draw_text();
    }

    // "Cogs . tick N" with a middle dot over a drop shadow, which batches into the same draw
    void draw_text() {
        if (assets_.state(font_) != cogs::assets::AssetState::Ready) {
            return;
        }
        const cogs::assets::Font &font = assets_.get(font_);
        text_.set_font(font.metrics, assets_.get(font.atlas).gpu);
        char line[64];
        std::snprintf(line, sizeof(line), "Cogs \xC2\xB7 tick %" PRIu64, ticks_);
        text_.draw(line,
                   {text_position.x + text_shadow_offset, text_position.y + text_shadow_offset},
                   text_size, {0.0, 0.0, 0.0, 0.6}, text_layer - 1);
        text_.draw(line, text_position, text_size, {1.0, 1.0, 1.0, 1.0}, text_layer);
    }

    cogs::render::Renderer renderer_;
    cogs::debug::DebugHost debug_; // after renderer_, so it is destroyed first
    cogs::assets::Vfs vfs_;
    cogs::assets::RendererTextureLoader texture_loader_{renderer_};
    cogs::assets::Assets assets_{vfs_, texture_loader_};
    cogs::assets::AssetHandle<cogs::assets::Texture> background_;
    cogs::assets::AssetHandle<cogs::assets::Texture> cog_;
    cogs::assets::AssetHandle<cogs::assets::Font> font_;
    cogs::assets::AssetHandle<cogs::assets::Sound> click_;
    cogs::assets::AssetHandle<cogs::assets::Sound> chime_;
    cogs::audio::Audio audio_;
    cogs::render::SpriteBatch sprites_{frame_arena()};
    cogs::render::TextBatch text_{sprites_};
    std::array<OrbitingCog, cog_count> cogs_ = make_cogs();
    cogs::input::ActionId quit_action_ = cogs::input::no_action;
    cogs::input::ActionId confirm_action_ = cogs::input::no_action;
    cogs::input::ActionId cancel_action_ = cogs::input::no_action;
    cogs::input::ActionId pause_action_ = cogs::input::no_action;
    bool paused_ = false;
    std::uint64_t confirms_ = 0;
    std::uint64_t sounds_played_ = 0;
    bool scene_created_ = false;
    std::uint64_t ticks_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t frames_drawn_ = 0;
    std::uint64_t overlay_frames_ = 0;
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
