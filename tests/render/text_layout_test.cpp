#include "cogs/render/text.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using cogs::render::FontMetrics;
using cogs::render::GlyphQuad;
using cogs::render::TextLayout;
using cogs::render::Vec2;

namespace {

// natively the source tree; on web the preloaded copies (tests/CMakeLists.txt)
const std::string tiny_font_path = std::string(COGS_TEST_FIXTURES_DIR) + "/fonts/tiny.json";
const std::string inter_font_path = std::string(COGS_PROJECT_ASSETS_DIR) + "/fonts/inter.json";

std::vector<std::uint8_t> read_file(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::span<const std::uint8_t> bytes_of(std::string_view text) {
    return {reinterpret_cast<const std::uint8_t *>(text.data()), text.size()};
}

FontMetrics load_font(const std::string &path) {
    FontMetrics font;
    std::string error;
    const bool parsed = font.parse(read_file(path), error);
    CAPTURE(error);
    REQUIRE(parsed);
    return font;
}

// every code point of `text`, with how many bytes each took
std::vector<std::pair<char32_t, std::size_t>> decode_all(std::string_view text) {
    std::vector<std::pair<char32_t, std::size_t>> decoded;
    std::size_t position = 0;
    while (position < text.size()) {
        const std::size_t start = position;
        const char32_t codepoint = cogs::render::decode_utf8(text, position);
        decoded.emplace_back(codepoint, position - start);
    }
    return decoded;
}

using Decoded = std::vector<std::pair<char32_t, std::size_t>>;
constexpr char32_t replacement = cogs::render::replacement_character;

} // namespace

TEST_CASE("UTF-8 decodes one to four byte sequences") {
    // "A", middle dot, euro sign, U+1F600
    CHECK(decode_all("A\xC2\xB7\xE2\x82\xAC\xF0\x9F\x98\x80") ==
          Decoded{{U'A', 1}, {0xB7, 2}, {0x20AC, 3}, {0x1F600, 4}});
}

TEST_CASE("malformed UTF-8 gives U+FFFD and moves on one byte") {
    CHECK(decode_all("\x80"
                     "A") == Decoded{{replacement, 1}, {U'A', 1}}); // stray continuation
    CHECK(decode_all("\xC0\xAF") == Decoded{{replacement, 1}, {replacement, 1}}); // overlong '/'
    CHECK(decode_all("\xED\xA0\x80") ==
          Decoded{{replacement, 1}, {replacement, 1}, {replacement, 1}}); // a surrogate
    CHECK(decode_all("\xF4\x90\x80\x80") ==
          Decoded{{replacement, 1}, {replacement, 1}, {replacement, 1}, {replacement, 1}});
    CHECK(decode_all("\xE2\x82") == Decoded{{replacement, 1}, {replacement, 1}}); // cut short
    CHECK(decode_all("\xC2"
                     "A") == Decoded{{replacement, 1}, {U'A', 1}});
    CHECK(decode_all("\xF8\x88\x80\x80\x80").front() ==
          std::make_pair(replacement, std::size_t{1}));
}

TEST_CASE("font metrics parse from msdf-atlas-gen's JSON") {
    const FontMetrics font = load_font(tiny_font_path);
    CHECK(font.glyph_count() == 4);
    CHECK(font.line_height() == 1.25f);
    CHECK(font.ascender() == 1.0f); // stored positive although the file's y points down
    CHECK(font.distance_range() == 4.0f);
    CHECK(font.atlas_width() == 64);
    CHECK(font.atlas_height() == 32);

    const cogs::render::Glyph *space = font.glyph(U' ');
    REQUIRE(space != nullptr);
    CHECK_FALSE(space->visible);
    CHECK(space->advance == 0.25f);
    const cogs::render::Glyph *letter = font.glyph(U'V');
    REQUIRE(letter != nullptr);
    CHECK(letter->visible);
    CHECK(letter->uv.u0 == 0.25f); // atlas texels over the atlas size
    CHECK(letter->uv.v0 == 0.0f);
    CHECK(letter->uv.u1 == 0.5f);
    CHECK(letter->uv.v1 == 0.75f);
    CHECK(font.glyph(U'B') == nullptr);

    CHECK(font.kerning(U'A', U'V') == -0.125f);
    CHECK(font.kerning(U'V', U'A') == 0.0f);
}

TEST_CASE("bad font JSON is refused with a reason and leaves the metrics empty") {
    const std::vector<std::string_view> bad = {
        "{ not json",
        "[1, 2]",
        R"({"atlas":{"distanceRange":4,"width":64,"height":32,"yOrigin":"top"}})",
        R"({"atlas":{"distanceRange":4,"width":64,"height":32,"yOrigin":"bottom"},
            "metrics":{"lineHeight":1.25,"ascender":1},"glyphs":[{"unicode":65,"advance":0.5}]})",
        R"({"atlas":{"distanceRange":4,"width":64,"height":32,"yOrigin":"top"},
            "metrics":{"lineHeight":1.25,"ascender":-1},"glyphs":[{"advance":0.5}]})",
        R"({"atlas":{"distanceRange":4,"width":64,"height":32,"yOrigin":"top"},
            "metrics":{"lineHeight":1.25,"ascender":-1},"glyphs":[]})",
    };
    for (std::string_view json : bad) {
        CAPTURE(json);
        FontMetrics font = load_font(tiny_font_path);
        std::string error;
        CHECK_FALSE(font.parse(bytes_of(json), error));
        CHECK_FALSE(error.empty());
        CHECK(font.empty());
    }
}

TEST_CASE("layout advances each glyph, applies kerning and places quads on the baseline") {
    const FontMetrics font = load_font(tiny_font_path);
    TextLayout layout;
    // size 8: an em is 8 units; the baseline is one ascender (8) below the top
    cogs::render::layout_text(font, "AV A", {10.0f, 20.0f}, 8.0f, layout);
    REQUIRE(layout.quads.size() == 3); // the space has no quad
    const GlyphQuad &first = layout.quads[0];
    CHECK(first.codepoint == U'A');
    CHECK(first.position.x == 12.0f); // pen 10 plus half the 4-unit-wide plane
    CHECK(first.position.y == 25.0f); // baseline 28 less half the 6-unit-tall plane
    CHECK(first.size.x == 4.0f);
    CHECK(first.size.y == 6.0f);
    CHECK(first.uv.u1 == 0.25f);
    CHECK_FALSE(first.fallback);
    // pen 10 + advance 4 + kerning -1
    CHECK(layout.quads[1].position.x == 15.0f);
    // V's advance 4 then the space's 2, unkerned
    CHECK(layout.quads[2].position.x == 21.0f);
    CHECK(layout.size.x == 13.0f); // the pen's travel from 10 to 23
    CHECK(layout.size.y == 10.0f); // one line of 1.25 ems

    const Vec2 measured = cogs::render::measure_text(font, "AV A", 8.0f);
    CHECK(measured.x == layout.size.x);
    CHECK(measured.y == layout.size.y);
}

TEST_CASE("a new line starts under the first at the line height, and the box takes the widest") {
    const FontMetrics font = load_font(tiny_font_path);
    TextLayout layout;
    cogs::render::layout_text(font, "A\nAVA", {0.0f, 0.0f}, 8.0f, layout);
    REQUIRE(layout.quads.size() == 4);
    CHECK(layout.quads[1].position.x == 2.0f);
    CHECK(layout.quads[1].position.y == layout.quads[0].position.y + 10.0f);
    CHECK(layout.size.x == 11.0f); // 4 - 1 + 4 + 4
    CHECK(layout.size.y == 20.0f);
}

TEST_CASE("a glyph the font lacks lays out as a fallback box with no kerning across it") {
    const FontMetrics font = load_font(tiny_font_path);
    TextLayout layout;
    // U+20AC is not in the font; neither is the U+FFFD a bad byte becomes
    cogs::render::layout_text(font,
                              "A\xE2\x82\xAC"
                              "V\xFF",
                              {0.0f, 0.0f}, 10.0f, layout);
    REQUIRE(layout.quads.size() == 4);
    CHECK(layout.quads[1].fallback);
    CHECK(layout.quads[1].codepoint == 0x20AC);
    CHECK(layout.quads[1].size.x > 0.0f);
    CHECK(layout.quads[1].size.y > 0.0f);
    CHECK(layout.quads[2].position.x == doctest::Approx(5.0f + 6.0f + 2.5f)); // fallback 0.6 em
    CHECK(layout.quads[3].fallback);
    CHECK(layout.quads[3].codepoint == replacement);
}

TEST_CASE("Inter's committed atlas carries its glyphs, middle dot and GPOS kerning") {
    const FontMetrics font = load_font(inter_font_path);
    CHECK(font.glyph_count() == 96); // printable ASCII and U+00B7
    REQUIRE(font.glyph(0xB7) != nullptr);
    CHECK(font.glyph(0xB7)->visible);
    CHECK(font.distance_range() == 6.0f);
    // Inter's own values at 2048 units per em (tools/fonts/gen_msdf.py reads them from GPOS)
    CHECK(font.glyph(U'A')->advance == 1413.0f / 2048.0f);
    CHECK(font.kerning(U'A', U'V') == -140.0f / 2048.0f);
    CHECK(font.kerning(U'T', U'o') == -160.0f / 2048.0f);

    const Vec2 kerned = cogs::render::measure_text(font, "AV", 32.0f);
    const float unkerned = (font.glyph(U'A')->advance + font.glyph(U'V')->advance) * 32.0f;
    CHECK(kerned.x == doctest::Approx(unkerned - 140.0f / 2048.0f * 32.0f));
}
