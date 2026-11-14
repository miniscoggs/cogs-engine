#include "scene.h"

#include "scenes/f1_smoke.h"
#include "scenes/guide_shots.h"

#include <algorithm>

namespace playground {

cogs::render::Camera2D letterbox_camera(std::uint32_t width, std::uint32_t height) {
    cogs::render::Camera2D camera;
    camera.viewport = {static_cast<float>(width), static_cast<float>(height)};
    camera.zoom = std::min(camera.viewport.x / scene_size.x, camera.viewport.y / scene_size.y);
    return camera;
}

std::unique_ptr<Scene> make_scene(std::string_view name, const SceneServices &services) {
    if (name == "f1_smoke") {
        return std::make_unique<F1SmokeScene>(services);
    }
    return make_guide_shot_scene(name, services);
}

} // namespace playground
