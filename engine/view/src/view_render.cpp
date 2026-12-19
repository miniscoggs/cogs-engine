// ViewTree::render, apart from view_tree.cpp so that only programs that flush link WebGPU.

#include "cogs/view/view_tree.h"

namespace cogs::view {

void ViewTree::render(render::RenderPass &pass, render::SpriteBatch &batch,
                      const assets::Assets &assets, Vec2 window) {
    for (ViewRoot which : {ViewRoot::World, ViewRoot::Screen}) {
        draw(batch, assets, which);
        batch.flush(pass, camera(which, window));
    }
}

} // namespace cogs::view
