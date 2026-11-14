#include "scene.h"

#include "scenes/f1_smoke.h"

namespace playground {

std::unique_ptr<Scene> make_scene(std::string_view name, const SceneServices &services) {
    if (name == "f1_smoke") {
        return std::make_unique<F1SmokeScene>(services);
    }
    return nullptr;
}

} // namespace playground
