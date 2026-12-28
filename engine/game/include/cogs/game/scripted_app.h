#pragma once

#include "cogs/assets/assets.h"
#include "cogs/assets/renderer_texture_loader.h"
#include "cogs/assets/vfs.h"
#include "cogs/audio/audio.h"
#include "cogs/core/app.h"
#include "cogs/core/log_tail.h"
#include "cogs/debug/debug_host.h"
#include "cogs/game/debug_library.h"
#include "cogs/game/game_runtime.h"
#include "cogs/render/renderer.h"
#include "cogs/render/sprite_batch.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::game {

// A relative path is looked up from the executable's folder.
struct ScriptedAppConfig {
    std::string bundle_path; // the game's Lua bundle; its .map beside it names TypeScript lines
    // where assets are looked up, in this order: the game's own folder, then the engine's
    std::vector<std::string> asset_dirs;
    std::vector<RuntimeModuleFactory> modules; // the optional parts its runtime has
    std::vector<DebugRegistration> debug_libraries; // those the build has
    bool needs_debug_flag = false; // the debug host stays off unless started with --debug
};

// An App that runs a TypeScript game: it owns the renderer, assets, audio and a GameRuntime (the
// view tree, tweens, game clock and script), so a game's executable is COGS_SCRIPTED_APP_MAIN with
// a bundle and an assets folder, to which the engine's own is added. It takes the launch flags every
// Cogs app does (--frames, --exit, --software, --capture, --overlay, --simulate, --frame-ms,
// --size, --display-scale, --safe-area, --storage, --replay, --resume, --no-error-pause, --debug,
// +command) and ends with an exit report whose last line is one JSON summary. A script error holds
// the game under the debug host's error panel where that is built and on, and is recovered from as
// GameRuntime does; once it cannot be, a report is saved and a message drawn without the script stays until the player
// closes the app, which then reports failure.
class ScriptedApp : public App {
  public:
    explicit ScriptedApp(ScriptedAppConfig config);
    ~ScriptedApp() override;

    AppResult init() override;
    bool claims_input(const SDL_Event &event) override;
    void command(std::string_view line) override;
    AppResult event(const SDL_Event &event) override;
    void frame(std::uint64_t real_delta_ns) override;
    void render(double alpha) override;
    void quit() override;

  private:
    void adopt_setup(); // the window title and actions startGame asked for, then after_load_
    void apply_fullscreen(); // does what the script last asked for, if anything
    view::Vec2 window_pixels() const;
    void update_metrics(); // hands the window's size, scale and safe area to the tree
    void show_error(const script::ScriptError &error);
    std::optional<debug::SavedReport> save_report(std::string_view reason,
                                                  const debug::ErrorReport *error);
    bool closes_failed_game(const SDL_Event &event) const;
    void draw_failure();

    LogTail log_tail_; // first, so that it outlives all that logs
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
    // the debug libraries', which use the above
    std::vector<std::function<void()>> before_load_;
    std::vector<std::function<void()>> before_frame_;
    std::vector<std::function<void()>> after_load_;
    std::vector<std::function<void()>> before_close_;
    std::string replay_path_;                    // --replay's file, until one of them takes it
    bool resume_ = false;                        // --resume, the same
    std::map<std::string, std::string> summary_; // what they add to the exit report
    bool gpu_created_ = false;
    bool event_claimed_ = false; // claims_input()'s answer, for the event() that follows it
    std::uint64_t frames_ = 0;
    std::uint64_t frames_drawn_ = 0;
    // frames that began with the clock paused, and the ticks they ran (none unless stepped)
    std::uint64_t paused_frames_ = 0;
    std::uint64_t paused_ticks_ = 0;
    std::uint64_t error_panel_frames_ = 0; // drawn with the error panel up
    std::uint64_t failure_frames_ = 0;     // drawn with the failure message
};

} // namespace cogs::game
