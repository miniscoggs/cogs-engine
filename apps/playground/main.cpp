#include "cogs/core/app_main.h"
#include "cogs/core/version.h"
#include "cogs/render/render.h"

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
};

} // namespace

COGS_APP_MAIN(PlaygroundApp)
