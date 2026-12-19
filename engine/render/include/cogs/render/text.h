#pragma once

#include "cogs/core/memory.h"
#include "cogs/render/sprite_batch.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::render {

// The next code point of UTF-8 text at `position`, which it moves past the sequence. A malformed
// sequence (stray continuation byte, overlong form, surrogate, beyond U+10FFFF or cut short)
// gives U+FFFD and moves on by one byte.
char32_t decode_utf8(std::string_view text, std::size_t &position);

inline constexpr char32_t replacement_character = 0xFFFD;

// A rectangle in ems, y down, relative to the pen on the baseline.
struct EmRect {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

struct Glyph {
    char32_t codepoint = 0;
    float advance = 0.0f; // ems
    bool visible = false; // false for blank glyphs such as the space, which have no quad
    EmRect plane;         // where the quad goes, including the distance range's margin
    UvRect uv;            // where it is in the atlas
};

// The layout half of an MSDF font: msdf-atlas-gen's JSON (tools/fonts/gen_msdf.py), which must
// have been made with -yorigin top. Its atlas texture is loaded separately. GPU-free.
class FontMetrics {
  public:
    FontMetrics();

    // Replaces these metrics; false, leaving them empty and setting `error`, on bad JSON.
    bool parse(std::span<const std::uint8_t> json, std::string &error);

    bool empty() const { return glyphs_.empty(); }
    std::size_t glyph_count() const { return glyphs_.size(); }
    const Glyph *glyph(char32_t codepoint) const;         // null when the font has none
    float kerning(char32_t first, char32_t second) const; // ems added to first's advance

    float line_height() const { return line_height_; }       // ems from one baseline to the next
    float ascender() const { return ascender_; }             // ems from the line's top to baseline
    float distance_range() const { return distance_range_; } // atlas texels
    std::uint32_t atlas_width() const { return atlas_width_; }
    std::uint32_t atlas_height() const { return atlas_height_; }

  private:
    struct KerningPair {
        std::uint64_t pair; // first << 32 | second, the sort key
        float advance;
    };

    void clear();

    std::vector<Glyph, StdAllocator<Glyph>> glyphs_;              // sorted by code point
    std::vector<KerningPair, StdAllocator<KerningPair>> kerning_; // sorted by pair
    float line_height_ = 0.0f;
    float ascender_ = 0.0f;
    float distance_range_ = 0.0f;
    std::uint32_t atlas_width_ = 0;
    std::uint32_t atlas_height_ = 0;
};

// One glyph of laid-out text, in world units.
struct GlyphQuad {
    char32_t codepoint = 0;
    Vec2 position; // centre
    Vec2 size;
    UvRect uv;
    bool fallback = false; // the font has no such glyph: draw a box, not the atlas
};

// Text laid out from the top left of its box: lines `line_height` apart, glyphs advanced and
// kerned, '\n' starting a new line. `size` is the em size in world units (the font size).
struct TextLayout {
    Vec2 size; // the layout box: widest line's advance by the lines' height
    std::vector<GlyphQuad, StdAllocator<GlyphQuad>> quads{
        StdAllocator<GlyphQuad>(MemCategory::render)};
};

// Lays out `text` into `layout`, reusing its storage; quads go in text order.
void layout_text(const FontMetrics &font, std::string_view text, Vec2 position, float size,
                 TextLayout &layout);
Vec2 measure_text(const FontMetrics &font, std::string_view text, float size);

using SpriteVector = std::vector<Sprite, StdAllocator<Sprite>>;

// Appends the sprites that draw laid-out text: an MSDF glyph from `atlas` for each quad, or an
// outlined box where the font lacks the glyph. Each starts as a copy of `base` (colour, layer).
void text_sprites(const FontMetrics &font, const Texture &atlas, const TextLayout &layout,
                  float size, const Sprite &base, SpriteVector &sprites);

// Draws text through a SpriteBatch: each glyph is a sprite shaded as MSDF from the font's atlas,
// so text batches with the frame's other sprites by layer and texture. Glyphs the font lacks
// draw as an outlined box.
class TextBatch {
  public:
    explicit TextBatch(SpriteBatch &sprites) : sprites_(&sprites) {}

    // Both must live until the sprite batch's flush; draw() does nothing until a font is set.
    void set_font(const FontMetrics &metrics, const Texture &atlas);

    // `position` is the top left of the text's box; returns the box's size. `color` is straight
    // alpha, as for sprites.
    Vec2 draw(std::string_view text, Vec2 position, float size, const Color &color,
              std::int32_t layer = 0);

  private:
    SpriteBatch *sprites_;
    const FontMetrics *metrics_ = nullptr;
    const Texture *atlas_ = nullptr;
    TextLayout layout_; // reused from draw to draw
    SpriteVector glyphs_{StdAllocator<Sprite>(MemCategory::render)};
};

} // namespace cogs::render
