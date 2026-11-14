#pragma once

// Small scenes that exist to be captured for the learning guide (tools/learn/capture_images.py):
// a cleared frame, the first triangle, the placeholder beside a loaded sprite, and MSDF text at
// two sizes.

#include "../scene.h"

#include "cogs/render/resources.h"
#include "cogs/render/text.h"

#include <memory>
#include <string_view>

namespace playground {

// null for a name that is not a guide shot
std::unique_ptr<Scene> make_guide_shot_scene(std::string_view name, const SceneServices &services);

// The parts every guide shot shares: a fixed clear colour, quit on the quit action, the
// letterboxed camera.
class GuideShotScene : public Scene {
  public:
    explicit GuideShotScene(const SceneServices &services);

    bool tick(const cogs::input::InputFrame &input, double tick_seconds) override;
    void draw(double alpha) override { static_cast<void>(alpha); }
    cogs::render::Camera2D camera(std::uint32_t width, std::uint32_t height) const override;

  protected:
    SceneServices services_;

  private:
    cogs::input::ActionId quit_action_;
};

// "clear": nothing but the clear colour.
class ClearScene final : public GuideShotScene {
  public:
    using GuideShotScene::GuideShotScene;
};

// "triangle": one triangle with a colour per vertex, drawn through the render interface directly
// with shaders/triangle.wgsl rather than the sprite batch.
class TriangleScene final : public GuideShotScene {
  public:
    using GuideShotScene::GuideShotScene;

    void encode(cogs::render::RenderPass &pass) override;

  private:
    bool create_gpu();

    cogs::render::Shader shader_;
    cogs::render::Pipeline pipeline_;
    cogs::render::Buffer vertices_;
    cogs::render::Buffer camera_;
    cogs::render::BindGroup camera_group_;
    bool gpu_tried_ = false;
};

// Scenes that label what they show with the MSDF font.
class LabelledScene : public GuideShotScene {
  public:
    explicit LabelledScene(const SceneServices &services);

  protected:
    // false until the font is ready; then labels and text draw through text_
    bool font_ready();

    cogs::render::TextBatch text_;
    cogs::assets::AssetHandle<cogs::assets::Font> font_;
};

// "placeholder": the loaded cog sprite beside a texture that does not exist, which draws as the
// asset system's magenta and black placeholder.
class PlaceholderScene final : public LabelledScene {
  public:
    explicit PlaceholderScene(const SceneServices &services);

    void draw(double alpha) override;
    void print_report() const override;

  private:
    cogs::assets::AssetHandle<cogs::assets::Texture> cog_;
    cogs::assets::AssetHandle<cogs::assets::Texture> missing_;
};

// "text_sizes": one line of MSDF text at a small and a large size, with room below for
// capture_images.py to paste the small line's pixels scaled up, as a bitmap font would look.
class TextSizesScene final : public LabelledScene {
  public:
    using LabelledScene::LabelledScene;

    void draw(double alpha) override;
    // the small line's box and where the scaled copy goes, in target pixels
    void print_report() const override;

  private:
    cogs::render::Vec2 small_box_size_;
};

} // namespace playground
