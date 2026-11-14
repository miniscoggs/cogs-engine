#include "cogs/core/app_main.h"
#include "cogs/core/version.h"
#include "cogs/render/render.h"
#include "cogs/render/renderer.h"

#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

constexpr double clear_cycle_seconds = 6.0; // one trip round the colour wheel
constexpr double two_pi = 6.283185307179586;

cogs::AppConfig playground_config() {
    cogs::AppConfig config;
    config.title = "Cogs playground";
    config.width = 1280;
    config.height = 720;
    config.tick_rate = 60;
    return config;
}

// A colour that moves round the hue wheel as the simulation ticks, so a frozen loop shows.
cogs::render::Color cycling_color(double seconds) {
    double phase = two_pi * seconds / clear_cycle_seconds;
    auto channel = [phase](double offset) { return 0.5 + 0.4 * std::sin(phase + offset); };
    return {channel(0.0), channel(two_pi / 3.0), channel(2.0 * two_pi / 3.0), 1.0};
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
        return renderer_.init(window(), options) ? cogs::AppResult::Continue
                                                 : cogs::AppResult::Failure;
    }

    cogs::AppResult event(const SDL_Event &event) override {
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            renderer_.resize(static_cast<std::uint32_t>(event.window.data1),
                             static_cast<std::uint32_t>(event.window.data2));
        }
        return App::event(event);
    }

    void tick() override { ++ticks_; }

    void render(double /*alpha*/) override {
        ++frames_;
        renderer_.set_clear_color(cycling_color(static_cast<double>(ticks_) * tick_seconds()));
        if (renderer_.begin_frame()) {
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
        renderer_.shutdown(); // before the host destroys the window
        double elapsed_seconds =
            static_cast<double>(clock().elapsed_ns()) / cogs::nanoseconds_per_second;
        std::printf("playground: %" PRIu64 " ticks, %" PRIu64 " frames (%" PRIu64
                    " drawn) in %.3f s\n",
                    ticks_, frames_, frames_drawn_, elapsed_seconds);
    }

  private:
    cogs::render::Renderer renderer_;
    std::uint64_t ticks_ = 0;
    std::uint64_t frames_ = 0;
    std::uint64_t frames_drawn_ = 0;
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
