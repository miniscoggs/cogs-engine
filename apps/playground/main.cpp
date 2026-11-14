#include "cogs/core/app_main.h"
#include "cogs/core/version.h"
#include "cogs/render/render.h"

#include <cinttypes>
#include <cstdint>
#include <cstdio>

namespace {

cogs::AppConfig playground_config() {
    cogs::AppConfig config;
    config.title = "Cogs playground";
    config.width = 1280;
    config.height = 720;
    config.tick_rate = 60;
    return config;
}

class PlaygroundApp : public cogs::App {
  public:
    PlaygroundApp() : App(playground_config()) {}

    cogs::AppResult init() override {
        std::printf("Cogs playground %s (%s)\n", cogs::version(), cogs::render::backend_name());
        return cogs::AppResult::Continue;
    }

    void tick() override { ++ticks_; }
    void render(double /*alpha*/) override { ++frames_; }

    void quit() override {
        double elapsed_seconds =
            static_cast<double>(clock().elapsed_ns()) / cogs::nanoseconds_per_second;
        std::printf("playground: %" PRIu64 " ticks, %" PRIu64 " frames in %.3f s\n", ticks_,
                    frames_, elapsed_seconds);
    }

  private:
    std::uint64_t ticks_ = 0;
    std::uint64_t frames_ = 0;
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
