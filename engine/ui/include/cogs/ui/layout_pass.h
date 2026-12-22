#pragma once

#include "cogs/assets/assets.h"
#include "cogs/view/view_tree.h"

#include <memory>

namespace cogs::ui {

// Works out the position and size of every node of one ViewTree that has a layout style (see
// ViewTree::set_layout), and the lines their texts wrap to. Its memory counts as `ui`.
class LayoutPass {
  public:
    LayoutPass();
    ~LayoutPass();
    LayoutPass(const LayoutPass &) = delete;
    LayoutPass &operator=(const LayoutPass &) = delete;

    // Call once a frame, after the frame's changes and before drawing; always with the same tree.
    // Returns whether it laid the tree out: it does nothing until a style, a text, the tree or the
    // window has changed, or a font it was waiting for has loaded. A text whose font is not ready
    // takes no space.
    bool run(view::ViewTree &tree, const assets::Assets &assets);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cogs::ui
