#pragma once

#include "cogs/core/time.h"
#include "cogs/render/render_pass.h"
#include "cogs/render/renderer.h"

#include <memory>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace cogs::debug {

// Where the overlay panel was last drawn, in target pixels; all zero while hidden.
struct PanelRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

// What the error panel shows. Plain text, so this library knows nothing of scripts.
struct ErrorReport {
    std::string what; // what was running
    std::string message;
    std::string traceback;
};

#if COGS_DEBUG_HOST

inline constexpr bool debug_host_built = true;

// Dear ImGui over the engine's renderer, with a frame-stats overlay toggled by F1. Per frame,
// inside Renderer::begin_frame() / end_frame(): begin_frame(app.last_step()), any ImGui calls of
// the app's own while it returns true, then end_frame(renderer.pass()) last, so the overlay
// draws over the scene. One host at a time; its ImGui memory counts as MemCategory::ui.
class DebugHost {
  public:
    DebugHost();
    ~DebugHost();
    DebugHost(const DebugHost &) = delete;
    DebugHost &operator=(const DebugHost &) = delete;

    // The renderer must be Ready and outlive the host; window is null for an offscreen renderer,
    // which then has no input. false, having logged why, when ImGui could not start.
    bool init(SDL_Window *window, render::Renderer &renderer);
    void shutdown(); // before the renderer shuts down
    bool initialised() const;

    // Every SDL event; true when it was the F1 toggle, which the app should then ignore.
    bool process_event(const SDL_Event &event);
    void set_visible(bool visible);
    bool visible() const;

    // Opens the error panel, or replaces what it shows, whether or not the overlay is visible; it
    // stays until its Resume button is pressed or hide_error().
    void show_error(ErrorReport report);
    void hide_error();
    bool take_resume(); // whether Resume was pressed since the last call

    // Records the frame's timing for the overlay; true when an ImGui frame is open, that is when
    // initialised with the overlay or the error panel shown.
    bool begin_frame(const StepResult &step);
    void end_frame(render::RenderPass &pass);

    PanelRect panel_rect() const;       // the stats panel
    PanelRect error_panel_rect() const; // likewise all zero while there is no error to show

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

#else

inline constexpr bool debug_host_built = false;

// COGS_DEBUG_HOST=OFF (Release): the same calls, doing nothing, so no ImGui is built or linked.
class DebugHost {
  public:
    bool init(SDL_Window *, render::Renderer &) { return true; }
    void shutdown() {}
    bool initialised() const { return false; }
    bool process_event(const SDL_Event &) { return false; }
    void set_visible(bool) {}
    bool visible() const { return false; }
    void show_error(ErrorReport) {}
    void hide_error() {}
    bool take_resume() { return false; }
    bool begin_frame(const StepResult &) { return false; }
    void end_frame(render::RenderPass &) {}
    PanelRect panel_rect() const { return {}; }
    PanelRect error_panel_rect() const { return {}; }
};

#endif

} // namespace cogs::debug
