#pragma once

#include "cogs/assets/assets.h"
#include "cogs/debug/debug_host.h"
#include "cogs/view/view_tree.h"

#include <functional>
#include <string_view>

namespace cogs::debug {

// Asked every frame the window is shown; null while there is no tree.
using ViewTreeSource = std::function<view::ViewTree *()>;

inline constexpr std::string_view view_window = "view";

// Adds the view tree display: both roots as trees, and the properties of a selected node, which is
// outlined on screen. `assets` names the sprites' textures and must outlive the host's frames.
void register_view(DebugHost &host, ViewTreeSource tree, const assets::Assets &assets);

} // namespace cogs::debug
