#include "scene.h"

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/app_main.h"
#include "cogs/core/memory.h"
#include "cogs/core/version.h"
#include "cogs/debug/debug_host.h"
#ifdef COGS_APP_DEBUG_PERF
#include "cogs/debug/perf.h"
#endif
#include "cogs/render/render.h"
#include "cogs/render/renderer.h"
#include "cogs/render/sprite_batch.h"

#include <SDL3/SDL_log.h>

#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

namespace {

constexpr std::string_view overlay_window = "perf"; // what --overlay shows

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
void print_memory_report(const cogs::MemoryStats &stats) {
    for (std::size_t index = 0; index < cogs::mem_category_count; ++index) {
        const cogs::CategoryStats &category = stats.categories[index];
        std::printf("playground: memory %-7s %10" PRIu64 " bytes now, %10" PRIu64 " peak (%" PRIu64
                    " allocations now, %" PRIu64 " peak)\n",
                    cogs::mem_category_name(static_cast<cogs::MemCategory>(index)),
                    category.current_bytes, category.peak_bytes, category.current_allocations,
                    category.peak_allocations);
    }
}

// What a run did, printed as one JSON line last of all for tools/tests/smoke.py.
struct RunSummary {
    std::string scene;
    std::uint64_t frames = 0;
    std::uint64_t frames_drawn = 0;
    std::uint64_t ticks = 0;
    cogs::render::FrameStats last_frame;
    playground::SceneStats scene_stats;
    std::uint64_t gpu_errors = 0;
};

void print_summary(const RunSummary &summary, const cogs::MemoryStats &memory) {
    std::printf(
        "{\"scene\":\"%s\",\"frames\":%" PRIu64 ",\"frames_drawn\":%" PRIu64 ",\"ticks\":%" PRIu64
        ",\"draw_calls\":%u,\"sprites\":%u,\"confirms\":%" PRIu64 ",\"voices_played\":%" PRIu64
        ",\"pointer_moves\":%" PRIu64 ",\"gpu_errors\":%" PRIu64 ",\"memory_peak_bytes\":{",
        summary.scene.c_str(), summary.frames, summary.frames_drawn, summary.ticks,
        summary.last_frame.draw_calls, summary.last_frame.sprites, summary.scene_stats.confirms,
        summary.scene_stats.voices_played, summary.scene_stats.pointer_moves, summary.gpu_errors);
    for (std::size_t index = 0; index < cogs::mem_category_count; ++index) {
        std::printf("%s\"%s\":%" PRIu64, index == 0 ? "" : ",",
                    cogs::mem_category_name(static_cast<cogs::MemCategory>(index)),
                    memory.categories[index].peak_bytes);
    }
    std::printf("}}\n");
}

class PlaygroundApp : public cogs::App {
  public:
    PlaygroundApp() : App(playground_config()) {}

    cogs::AppResult init() override {
#ifdef COGS_APP_DEBUG_PERF
        cogs::debug::register_perf(debug_);
#endif
        std::printf("Cogs playground %s (%s)\n", cogs::version(), cogs::render::backend_name());
        const cogs::CommandLine &command_line = config().command_line;
        summary_.scene = command_line.scene.empty() ? std::string(playground::default_scene_name)
                                                    : command_line.scene;
        cogs::render::RenderOptions options;
        options.software = command_line.software;
        options.capture = !command_line.capture_path.empty();
        if (!renderer_.init(window(), options) || !vfs_.mount(COGS_PLAYGROUND_ENGINE_ASSETS_DIR) ||
            !vfs_.mount(COGS_PLAYGROUND_ASSETS_DIR)) {
            return cogs::AppResult::Failure;
        }
        audio_.init(); // a machine with no playback device runs silent
        scene_ = playground::make_scene(summary_.scene,
                                        {renderer_, assets_, audio_, sprites_, action_map()});
        if (scene_ == nullptr) {
            SDL_Log("playground: unknown scene '%s' (scenes: %.*s)", summary_.scene.c_str(),
                    static_cast<int>(playground::scene_names.size()),
                    playground::scene_names.data());
            return cogs::AppResult::Failure;
        }
        return cogs::AppResult::Continue;
    }

    bool claims_input(const SDL_Event &event) override { return debug_.claims_input(event); }

    void command(std::string_view line) override {
        if (!debug_.run_command(line)) {
            App::command(line);
        }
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
        ++summary_.ticks;
        if (!scene_->tick(input(), tick_seconds())) {
            request_quit();
        }
    }

    void render(double alpha) override {
        ++summary_.frames;
        if (renderer_.state() == cogs::render::RendererState::Failed) {
            // nothing can draw again, eg the device was lost or never came on web
            SDL_Log("playground: the renderer failed; quitting");
            request_quit(cogs::AppResult::Failure);
            return;
        }
        assets_.pump();
        audio_.pump();
        scene_->draw(alpha);
        if (renderer_.begin_frame()) {
            if (!gpu_created_) { // begin_frame() is true only once the renderer is Ready
                sprites_.create(renderer_);
                debug_.init(window(), renderer_); // without it the playground runs on, no overlay
                gpu_created_ = true;
            }
            sprites_.flush(renderer_.pass(), scene_->camera(renderer_.width(), renderer_.height()));
            scene_->encode(renderer_.pass());
            debug_.begin_frame(last_step());
            debug_.end_frame(renderer_.pass()); // last, over the scene
            if (debug_.window_rect(overlay_window).width > 0.0f) {
                ++overlay_frames_;
            }
            renderer_.end_frame();
            ++summary_.frames_drawn;
        }
    }

    void quit() override {
        const std::string &capture_path = config().command_line.capture_path;
        if (!capture_path.empty() &&
            cogs::render::write_png(renderer_.capture(), capture_path.c_str())) {
            std::printf("playground: wrote %s\n", capture_path.c_str());
        }
        // tools/verify.py checks the draw calls against the scene's batching
        summary_.last_frame = renderer_.frame_stats();
        std::printf("playground: last frame %u draw calls, %u sprites\n",
                    summary_.last_frame.draw_calls, summary_.last_frame.sprites);
        // tools/verify.py expects "overlay drawn" with a panel on its --overlay run;
        // screenshot tooling crops to the panel
        const cogs::debug::PanelRect panel = debug_.window_rect(overlay_window);
        std::printf("playground: overlay drawn %" PRIu64 " frames, panel %.0fx%.0f at %.0f,%.0f\n",
                    overlay_frames_, static_cast<double>(panel.width),
                    static_cast<double>(panel.height), static_cast<double>(panel.x),
                    static_cast<double>(panel.y));
        summary_.gpu_errors = renderer_.error_count();
        if (summary_.gpu_errors != 0) {
            // tools/verify.py fails a smoke run that prints "WebGPU errors"
            std::printf("playground: %" PRIu64 " WebGPU errors\n", summary_.gpu_errors);
        }
        if (scene_ != nullptr) {
            scene_->print_report();
            summary_.scene_stats = scene_->stats();
        }
        std::printf("playground: audio %s, %" PRIu64 " sounds played\n",
                    audio_.is_open() ? audio_.driver_name() : "off",
                    summary_.scene_stats.voices_played);
        audio_.shutdown();
        assets_.release_scope(cogs::assets::AssetScope::Scene);
        debug_.shutdown();
        renderer_.shutdown(); // before the host destroys the window
        double elapsed_seconds =
            static_cast<double>(clock().elapsed_ns()) / cogs::nanoseconds_per_second;
        std::printf("playground: %" PRIu64 " ticks, %" PRIu64 " frames (%" PRIu64
                    " drawn) in %.3f s\n",
                    summary_.ticks, summary_.frames, summary_.frames_drawn, elapsed_seconds);
        // before the host frees the window and SDL quits
        const cogs::MemoryStats memory = cogs::memory::stats();
        print_memory_report(memory);
        print_summary(summary_, memory);
    }

  private:
    cogs::render::Renderer renderer_;
    cogs::debug::DebugHost debug_; // after renderer_, so it is destroyed first
    cogs::assets::Vfs vfs_;
    cogs::assets::RendererTextureLoader texture_loader_{renderer_};
    cogs::assets::Assets assets_{vfs_, texture_loader_};
    cogs::audio::Audio audio_;
    cogs::render::SpriteBatch sprites_{frame_arena()};
    std::unique_ptr<playground::Scene> scene_; // after the services it uses, so it goes first
    bool gpu_created_ = false;
    RunSummary summary_;
    std::uint64_t overlay_frames_ = 0;
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
