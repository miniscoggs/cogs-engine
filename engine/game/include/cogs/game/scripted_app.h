#pragma once

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/app.h"
#include "cogs/debug/debug_host.h"
#include "cogs/game/game_runtime.h"
#include "cogs/render/renderer.h"
#include "cogs/render/sprite_batch.h"

#include <SDL3/SDL_touch.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cogs::dev {
class HotReload; // in debug desktop builds only (COGS_DEV_TOOLS)
}

namespace cogs::game {

struct ScriptedAppConfig {
    std::string bundle_path; // the game's Lua bundle; its .map beside it names TypeScript lines
    std::string assets_dir;  // mounted as the game's assets
    std::vector<RuntimeModuleFactory> modules; // the optional parts its runtime has
};

// An App that runs a TypeScript game: it owns the renderer, assets, audio and a GameRuntime (the
// view tree, tweens, game clock and script), so a game's executable is COGS_SCRIPTED_APP_MAIN with
// a bundle and an assets folder. It takes the launch flags every Cogs app does (--frames, --exit,
// --software, --capture, --overlay, --simulate, --size, --display-scale,
// --safe-area, --storage, --no-error-pause) and ends with an exit report whose last line is
// one JSON summary. A script error holds the game under the debug host's error panel where that is
// built, and is recovered from as GameRuntime does; once it cannot be, a message drawn without the
// script stays until the player closes the app, which then reports failure. Built with COGS_DEV_TOOLS, it reloads the game when its bundle changes.
class ScriptedApp : public App {
  public:
    explicit ScriptedApp(ScriptedAppConfig config);
    ~ScriptedApp() override;

    AppResult init() override;
    bool claims_input(const SDL_Event &event) override;
    AppResult event(const SDL_Event &event) override;
    void frame(std::uint64_t real_delta_ns) override;
    void render(double alpha) override;
    void quit() override;

  private:
    void adopt_setup(); // the window title and actions startGame asked for
    void apply_fullscreen(); // does what the script last asked for, if anything
    view::Vec2 window_pixels() const;
    void update_metrics(); // hands the window's size, scale and safe area to the tree
    bool over_overlay(float x, float y) const;
    void show_error(const script::ScriptError &error);
    bool closes_failed_game(const SDL_Event &event) const;
    void draw_failure();

    ScriptedAppConfig app_config_;
    std::string name_; // the bundle's file name without .lua, which prefixes the report lines
    render::Renderer renderer_;
    debug::DebugHost debug_; // after renderer_, so it is destroyed first
    assets::Vfs vfs_;
    assets::RendererTextureLoader texture_loader_{renderer_};
    assets::Assets assets_{vfs_, texture_loader_};
    audio::Audio audio_;
    render::SpriteBatch sprites_{frame_arena()};
    std::unique_ptr<GameRuntime> runtime_; // after the services it uses, so it goes first
    std::unique_ptr<dev::HotReload> hot_reload_; // null unless built with COGS_DEV_TOOLS
    bool gpu_created_ = false;
    // mouse buttons (bit n-1 for button n) and fingers whose press began on the overlay's panel,
    // and buttons whose press began on the game: each keeps its pointer until released
    std::uint32_t overlay_buttons_ = 0;
    std::uint32_t game_buttons_ = 0;
    std::vector<SDL_FingerID> overlay_fingers_;
    std::uint64_t frames_ = 0;
    std::uint64_t frames_drawn_ = 0;
    // frames that began with the clock paused, and the ticks they ran (none unless stepped)
    std::uint64_t paused_frames_ = 0;
    std::uint64_t paused_ticks_ = 0;
    std::uint64_t error_panel_frames_ = 0; // drawn with the error panel up
    std::uint64_t failure_frames_ = 0;     // drawn with the failure message
};

} // namespace cogs::game
