#pragma once

#include "cogs/assets/assets.h"
#include "cogs/debug/debug_host.h"

#include <string_view>

namespace cogs::debug {

inline constexpr std::string_view assets_window = "assets";

// Adds the assets display: every scope with what it holds. `assets` must outlive the host's
// frames.
void register_assets(DebugHost &host, const assets::Assets &assets);

} // namespace cogs::debug
