#pragma once

#include "cogs/render/sprite_batch.h"

#include <span>
#include <string_view>

namespace cogs::render {

// Fills the viewport (in pixels) with a flat colour and writes the lines in its middle, for when
// neither a script nor an asset can be relied on. The letters are the engine's own: A to Z, the
// full stop and the space, others left blank. `letter_pixel` is the size of one of the squares a
// letter is made of (7 high), made smaller when a line would not fit.
void draw_message_screen(SpriteBatch &sprites, RenderPass &pass, Vec2 viewport, float letter_pixel,
                         std::span<const std::string_view> lines);

} // namespace cogs::render
