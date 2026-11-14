#pragma once

// Foundation 1's done-when scene: a background, 50 cogs orbiting on three layers, a text line
// with the tick count, a click on confirm, a chime on cancel, P pauses, a pointer press moves the
// nearest cog under it, and quit closes.

#include "../scene.h"

#include "cogs/render/text.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace playground {

class F1SmokeScene final : public Scene {
  public:
    static constexpr float scene_width = scene_size.x; // world units the camera fits to the target
    static constexpr float scene_height = scene_size.y;

    struct TextBox {
        cogs::render::Vec2 position; // top left, world units
        cogs::render::Vec2 size;
    };

    explicit F1SmokeScene(const SceneServices &services);

    bool tick(const cogs::input::InputFrame &input, double tick_seconds) override;
    void draw(double alpha) override;
    cogs::render::Camera2D camera(std::uint32_t width, std::uint32_t height) const override;
    void print_report() const override;

    // the tick line as last drawn; zero size until the font is ready
    const TextBox &text_box() const { return text_box_; }

  private:
    static constexpr std::size_t cog_count = 50;

    // One cog on a circular orbit; ticks advance the angle, frames draw between the last two.
    struct OrbitingCog {
        std::int32_t layer = 1;
        float radius = 0.0f;
        float size = 0.0f;
        double angular_speed = 0.0; // radians per second; negative is anticlockwise
        double previous_angle = 0.0;
        double angle = 0.0;
    };

    static std::array<OrbitingCog, cog_count> make_cogs();
    void play(cogs::assets::AssetHandle<cogs::assets::Sound> sound);
    void print_sound(const char *name, cogs::assets::AssetHandle<cogs::assets::Sound> handle) const;
    void move_nearest_cog(cogs::input::PointerPosition position);
    void draw_text();

    SceneServices services_;
    cogs::render::TextBatch text_;
    cogs::assets::AssetHandle<cogs::assets::Texture> background_;
    cogs::assets::AssetHandle<cogs::assets::Texture> cog_;
    cogs::assets::AssetHandle<cogs::assets::Font> font_;
    cogs::assets::AssetHandle<cogs::assets::Sound> click_;
    cogs::assets::AssetHandle<cogs::assets::Sound> chime_;
    cogs::input::ActionId quit_action_;
    cogs::input::ActionId confirm_action_;
    cogs::input::ActionId cancel_action_;
    cogs::input::ActionId pause_action_;
    std::array<OrbitingCog, cog_count> cogs_ = make_cogs();
    bool paused_ = false;
    std::uint64_t ticks_ = 0;
    TextBox text_box_;
};

} // namespace playground
