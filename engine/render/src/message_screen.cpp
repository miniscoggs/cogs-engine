#include "cogs/render/message_screen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cogs::render {

namespace {

constexpr int glyph_columns = 5;
constexpr int glyph_rows = 7;
constexpr int glyph_advance = 6;  // columns from one letter to the next
constexpr int line_advance = 14;  // rows from one line to the next
constexpr int margin_columns = 4; // kept clear on either side of the longest line

constexpr Color background_color = {0.09, 0.10, 0.13, 1.0};
constexpr Color letter_color = {0.92, 0.93, 0.95, 1.0};

using GlyphRows = std::array<std::uint8_t, glyph_rows>; // the leftmost column is the highest bit

constexpr std::array<GlyphRows, 26> letters = {{
    {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}, // A
    {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}, // B
    {0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}, // C
    {0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110}, // D
    {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}, // E
    {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}, // F
    {0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01110}, // G
    {0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}, // H
    {0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}, // I
    {0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100}, // J
    {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}, // K
    {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}, // L
    {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}, // M
    {0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001, 0b10001}, // N
    {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}, // O
    {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}, // P
    {0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}, // Q
    {0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}, // R
    {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}, // S
    {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}, // T
    {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}, // U
    {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}, // V
    {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b11011, 0b10001}, // W
    {0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}, // X
    {0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100}, // Y
    {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}, // Z
}};
constexpr GlyphRows full_stop = {0, 0, 0, 0, 0, 0b01100, 0b01100};
constexpr GlyphRows blank = {};

const GlyphRows &glyph_for(char character) {
    if (character >= 'A' && character <= 'Z') {
        return letters[static_cast<std::size_t>(character - 'A')];
    }
    return character == '.' ? full_stop : blank;
}

float line_columns(std::string_view line) {
    return static_cast<float>(line.size() * glyph_advance);
}

} // namespace

void draw_message_screen(SpriteBatch &sprites, RenderPass &pass, Vec2 viewport, float letter_pixel,
                         std::span<const std::string_view> lines) {
    Camera2D camera;
    camera.viewport = viewport;
    camera.position = {viewport.x / 2.0f, viewport.y / 2.0f}; // so world units are window pixels
    Sprite backdrop;
    backdrop.position = camera.position;
    backdrop.size = viewport;
    backdrop.color = background_color;
    sprites.draw(backdrop);

    float columns = 1.0f;
    for (std::string_view line : lines) {
        columns = std::max(columns, line_columns(line) + 2.0f * margin_columns);
    }
    const float pixel = std::max(1.0f, std::floor(std::min(letter_pixel, viewport.x / columns)));
    const float rows = static_cast<float>(lines.size() * line_advance);
    float top = std::floor((viewport.y - rows * pixel) / 2.0f);
    for (std::string_view line : lines) {
        float left = std::floor((viewport.x - line_columns(line) * pixel) / 2.0f);
        for (char character : line) {
            const GlyphRows &glyph = glyph_for(character);
            for (int row = 0; row < glyph_rows; ++row) {
                for (int column = 0; column < glyph_columns; ++column) {
                    if ((glyph[static_cast<std::size_t>(row)] >> (glyph_columns - 1 - column) & 1) == 0) {
                        continue;
                    }
                    Sprite square;
                    square.position = {left + (static_cast<float>(column) + 0.5f) * pixel,
                                       top + (static_cast<float>(row) + 0.5f) * pixel};
                    square.size = {pixel, pixel};
                    square.color = letter_color;
                    square.layer = 1;
                    sprites.draw(square);
                }
            }
            left += glyph_advance * pixel;
        }
        top += line_advance * pixel;
    }
    sprites.flush(pass, camera);
}

} // namespace cogs::render
