#pragma once

// The playground's own tiny scene interface: one piece of content at a time, picked with
// --scene. Not the engine's scene system, which games use from TypeScript.

#include "cogs/assets/assets.h"
#include "cogs/audio/audio.h"
#include "cogs/input/input.h"
#include "cogs/render/render_pass.h"
#include "cogs/render/renderer.h"
#include "cogs/render/sprite_batch.h"

#include <cstdint>
#include <memory>
#include <string_view>

namespace playground {

// The engine services the playground owns and lends to its scene.
struct SceneServices {
    cogs::render::Renderer &renderer;
    cogs::assets::Assets &assets;
    cogs::audio::Audio &audio;
    cogs::render::SpriteBatch &sprites;
    const cogs::input::ActionMap &actions;
};

// What a scene did, for the playground's exit summary.
struct SceneStats {
    std::uint64_t confirms = 0;
    std::uint64_t voices_played = 0;
    std::uint64_t pointer_moves = 0; // pointer presses that moved something
};

// The playground pumps assets and audio each frame and flushes `sprites` through camera() after
// draw(). Assets a scene loads into AssetScope::Scene are released when the playground quits.
class Scene {
  public:
    virtual ~Scene() = default;

    // false asks the playground to quit
    virtual bool tick(const cogs::input::InputFrame &input, double tick_seconds) = 0;
    // queues this frame's sprites and sets the clear colour, before the frame begins
    virtual void draw(double alpha) = 0;
    virtual cogs::render::Camera2D camera(std::uint32_t width, std::uint32_t height) const = 0;
    // draws straight into the frame's pass after the sprites, on a Ready renderer
    virtual void encode(cogs::render::RenderPass &pass) { static_cast<void>(pass); }
    virtual void print_report() const {} // the scene's own lines in the exit report

    const SceneStats &stats() const { return stats_; }

  protected:
    SceneStats stats_;
};

inline constexpr std::string_view default_scene_name = "f1_smoke";
// for the unknown-scene message
inline constexpr std::string_view scene_names =
    "f1_smoke, clear, triangle, placeholder, text_sizes";

// the world size every playground scene is laid out in, at the window's default size
inline constexpr cogs::render::Vec2 scene_size = {1280.0f, 720.0f};

// fits scene_size to a target, letterboxed, with world 0,0 at the centre
cogs::render::Camera2D letterbox_camera(std::uint32_t width, std::uint32_t height);

// null for an unknown name
std::unique_ptr<Scene> make_scene(std::string_view name, const SceneServices &services);

} // namespace playground
