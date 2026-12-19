// MSDF font metrics, UTF-8 decoding, text layout and TextBatch. GPU-free: TextBatch only hands
// sprites to a SpriteBatch, so cogs_tests links this file without WebGPU.

#include "cogs/render/text.h"

#include <json.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>

namespace cogs::render {

namespace {

// where a glyph the font lacks draws its box, in ems, and how far it advances
constexpr EmRect fallback_box = {0.08f, -0.7f, 0.52f, 0.0f};
constexpr float fallback_advance = 0.6f;
constexpr float fallback_edge = 0.06f; // the box outline's thickness, ems

constexpr bool is_continuation(unsigned char byte) { return (byte & 0xC0) == 0x80; }

// The JSON parse's one allocation, counted as assets memory like the file it came from.
class JsonDocument {
  public:
    explicit JsonDocument(std::span<const std::uint8_t> json) {
        json_parse_result_s result{};
        root_ = json_parse_ex(json.data(), json.size(), json_parse_flags_default, allocate, this,
                              &result);
        error_ = result.error;
    }
    ~JsonDocument() {
        if (block_ != nullptr) {
            memory::allocator(MemCategory::assets).deallocate(block_, block_size_, alignment);
        }
    }
    JsonDocument(const JsonDocument &) = delete;
    JsonDocument &operator=(const JsonDocument &) = delete;

    json_value_s *root() const { return root_; }
    std::size_t error() const { return error_; }

  private:
    static constexpr std::size_t alignment = alignof(std::max_align_t);

    static void *allocate(void *user_data, std::size_t size) {
        auto *document = static_cast<JsonDocument *>(user_data);
        document->block_ = memory::allocator(MemCategory::assets).allocate(size, alignment);
        document->block_size_ = size;
        return document->block_;
    }

    json_value_s *root_ = nullptr;
    std::size_t error_ = 0;
    void *block_ = nullptr;
    std::size_t block_size_ = 0;
};

json_value_s *member(const json_object_s *object, const char *name) {
    if (object == nullptr) {
        return nullptr;
    }
    const std::size_t name_size = std::strlen(name);
    for (json_object_element_s *element = object->start; element != nullptr;
         element = element->next) {
        if (element->name->string_size == name_size &&
            std::memcmp(element->name->string, name, name_size) == 0) {
            return element->value;
        }
    }
    return nullptr;
}

json_object_s *object_member(const json_object_s *object, const char *name) {
    json_value_s *value = member(object, name);
    return value != nullptr ? json_value_as_object(value) : nullptr;
}

json_array_s *array_member(const json_object_s *object, const char *name) {
    json_value_s *value = member(object, name);
    return value != nullptr ? json_value_as_array(value) : nullptr;
}

bool number_member(const json_object_s *object, const char *name, double &number) {
    json_value_s *value = member(object, name);
    json_number_s *json_number = value != nullptr ? json_value_as_number(value) : nullptr;
    char text[64];
    if (json_number == nullptr || json_number->number_size >= sizeof(text)) {
        return false;
    }
    std::memcpy(text, json_number->number, json_number->number_size);
    text[json_number->number_size] = '\0';
    number = std::strtod(text, nullptr); // JSON numbers are valid C-locale numbers
    return true;
}

bool float_member(const json_object_s *object, const char *name, float &number) {
    double value = 0.0;
    if (!number_member(object, name, value)) {
        return false;
    }
    number = static_cast<float>(value);
    return true;
}

bool rect_member(const json_object_s *object, const char *name, EmRect &rect) {
    const json_object_s *bounds = object_member(object, name);
    return float_member(bounds, "left", rect.left) && float_member(bounds, "top", rect.top) &&
           float_member(bounds, "right", rect.right) && float_member(bounds, "bottom", rect.bottom);
}

bool codepoint_member(const json_object_s *object, const char *name, char32_t &codepoint) {
    double value = 0.0;
    if (!number_member(object, name, value) || value < 0.0 || value > 0x10FFFF) {
        return false;
    }
    codepoint = static_cast<char32_t>(value);
    return true;
}

std::uint64_t pair_key(char32_t first, char32_t second) {
    return std::uint64_t{first} << 32 | std::uint64_t{second};
}

// The root behind layout_text and measure_text; `layout` may be null.
Vec2 lay_out(const FontMetrics &font, std::string_view text, Vec2 position, float size,
             TextLayout *layout) {
    if (layout != nullptr) {
        layout->quads.clear();
    }
    const float baseline_offset = font.ascender() * size;
    float line_top = position.y;
    float pen_x = position.x;
    float widest = 0.0f;
    std::size_t line_count = 1;
    char32_t previous = 0;
    std::size_t index = 0;
    while (index < text.size()) {
        const char32_t codepoint = decode_utf8(text, index);
        if (codepoint == U'\n') {
            widest = std::max(widest, pen_x - position.x);
            pen_x = position.x;
            line_top += font.line_height() * size;
            ++line_count;
            previous = 0;
            continue;
        }
        const Glyph *glyph = font.glyph(codepoint);
        if (previous != 0) {
            pen_x += font.kerning(previous, codepoint) * size;
        }
        const bool fallback = glyph == nullptr;
        const EmRect &plane = fallback ? fallback_box : glyph->plane;
        if (layout != nullptr && (fallback || glyph->visible)) {
            GlyphQuad quad;
            quad.codepoint = codepoint;
            quad.position = {pen_x + (plane.left + plane.right) * 0.5f * size,
                             line_top + baseline_offset + (plane.top + plane.bottom) * 0.5f * size};
            quad.size = {(plane.right - plane.left) * size, (plane.bottom - plane.top) * size};
            quad.fallback = fallback;
            if (!fallback) {
                quad.uv = glyph->uv;
            }
            layout->quads.push_back(quad);
        }
        pen_x += (fallback ? fallback_advance : glyph->advance) * size;
        previous = fallback ? 0 : codepoint;
    }
    widest = std::max(widest, pen_x - position.x);
    const Vec2 box = {widest, static_cast<float>(line_count) * font.line_height() * size};
    if (layout != nullptr) {
        layout->size = box;
    }
    return box;
}

} // namespace

char32_t decode_utf8(std::string_view text, std::size_t &position) {
    const auto lead = static_cast<unsigned char>(text[position]);
    if (lead < 0x80) {
        ++position;
        return lead;
    }
    std::size_t length = 0;
    char32_t codepoint = 0;
    char32_t smallest = 0; // below this the sequence is overlong
    if ((lead & 0xE0) == 0xC0) {
        length = 2;
        codepoint = lead & 0x1Fu;
        smallest = 0x80;
    } else if ((lead & 0xF0) == 0xE0) {
        length = 3;
        codepoint = lead & 0x0Fu;
        smallest = 0x800;
    } else if ((lead & 0xF8) == 0xF0) {
        length = 4;
        codepoint = lead & 0x07u;
        smallest = 0x10000;
    } else {
        ++position; // a continuation byte or 0xF8 and above cannot start a sequence
        return replacement_character;
    }
    if (text.size() - position < length) {
        ++position;
        return replacement_character;
    }
    for (std::size_t offset = 1; offset < length; ++offset) {
        const auto byte = static_cast<unsigned char>(text[position + offset]);
        if (!is_continuation(byte)) {
            ++position;
            return replacement_character;
        }
        codepoint = codepoint << 6 | (byte & 0x3Fu);
    }
    if (codepoint < smallest || codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        ++position;
        return replacement_character;
    }
    position += length;
    return codepoint;
}

FontMetrics::FontMetrics()
    : glyphs_(StdAllocator<Glyph>(MemCategory::assets)),
      kerning_(StdAllocator<KerningPair>(MemCategory::assets)) {}

void FontMetrics::clear() {
    glyphs_.clear();
    kerning_.clear();
    line_height_ = 0.0f;
    ascender_ = 0.0f;
    distance_range_ = 0.0f;
    atlas_width_ = 0;
    atlas_height_ = 0;
}

bool FontMetrics::parse(std::span<const std::uint8_t> json, std::string &error) {
    clear();
    JsonDocument document(json);
    const json_object_s *root =
        document.root() != nullptr ? json_value_as_object(document.root()) : nullptr;
    if (root == nullptr) {
        error = document.error() != 0 ? "the font JSON does not parse"
                                      : "the font JSON is not an object";
        return false;
    }
    const json_object_s *atlas = object_member(root, "atlas");
    const json_object_s *metrics = object_member(root, "metrics");
    const json_array_s *glyphs = array_member(root, "glyphs");
    double width = 0.0;
    double height = 0.0;
    float ascender = 0.0f;
    json_value_s *y_origin = member(atlas, "yOrigin");
    json_string_s *y_origin_text = y_origin != nullptr ? json_value_as_string(y_origin) : nullptr;
    if (glyphs == nullptr || !float_member(atlas, "distanceRange", distance_range_) ||
        !number_member(atlas, "width", width) || !number_member(atlas, "height", height) ||
        width < 1.0 || height < 1.0 || !float_member(metrics, "lineHeight", line_height_) ||
        !float_member(metrics, "ascender", ascender)) {
        error = "the font JSON lacks its atlas or metrics";
        clear();
        return false;
    }
    if (y_origin_text == nullptr ||
        std::string_view(y_origin_text->string, y_origin_text->string_size) != "top") {
        error = "the font atlas must be made with -yorigin top";
        clear();
        return false;
    }
    atlas_width_ = static_cast<std::uint32_t>(width);
    atlas_height_ = static_cast<std::uint32_t>(height);
    ascender_ = -ascender; // y down, so the ascender is negative in the file

    glyphs_.reserve(glyphs->length);
    for (json_array_element_s *element = glyphs->start; element != nullptr;
         element = element->next) {
        const json_object_s *entry = json_value_as_object(element->value);
        Glyph glyph;
        if (!codepoint_member(entry, "unicode", glyph.codepoint) ||
            !float_member(entry, "advance", glyph.advance)) {
            error = "a glyph in the font JSON lacks its code point or advance";
            clear();
            return false;
        }
        EmRect atlas_bounds;
        glyph.visible = member(entry, "planeBounds") != nullptr;
        if (glyph.visible) {
            if (!rect_member(entry, "planeBounds", glyph.plane) ||
                !rect_member(entry, "atlasBounds", atlas_bounds)) {
                error = "a glyph in the font JSON has incomplete bounds";
                clear();
                return false;
            }
            glyph.uv = {atlas_bounds.left / static_cast<float>(atlas_width_),
                        atlas_bounds.top / static_cast<float>(atlas_height_),
                        atlas_bounds.right / static_cast<float>(atlas_width_),
                        atlas_bounds.bottom / static_cast<float>(atlas_height_)};
        }
        glyphs_.push_back(glyph);
    }
    std::sort(glyphs_.begin(), glyphs_.end(), [](const Glyph &left, const Glyph &right) {
        return left.codepoint < right.codepoint;
    });

    if (const json_array_s *pairs = array_member(root, "kerning"); pairs != nullptr) {
        kerning_.reserve(pairs->length);
        for (json_array_element_s *element = pairs->start; element != nullptr;
             element = element->next) {
            const json_object_s *entry = json_value_as_object(element->value);
            char32_t first = 0;
            char32_t second = 0;
            KerningPair pair{};
            if (!codepoint_member(entry, "unicode1", first) ||
                !codepoint_member(entry, "unicode2", second) ||
                !float_member(entry, "advance", pair.advance)) {
                error = "a kerning pair in the font JSON is incomplete";
                clear();
                return false;
            }
            pair.pair = pair_key(first, second);
            kerning_.push_back(pair);
        }
        std::sort(kerning_.begin(), kerning_.end(),
                  [](const KerningPair &left, const KerningPair &right) {
                      return left.pair < right.pair;
                  });
    }
    if (glyphs_.empty()) {
        error = "the font JSON has no glyphs";
        clear();
        return false;
    }
    return true;
}

const Glyph *FontMetrics::glyph(char32_t codepoint) const {
    auto found = std::lower_bound(
        glyphs_.begin(), glyphs_.end(), codepoint,
        [](const Glyph &glyph, char32_t wanted) { return glyph.codepoint < wanted; });
    return found != glyphs_.end() && found->codepoint == codepoint ? &*found : nullptr;
}

float FontMetrics::kerning(char32_t first, char32_t second) const {
    const std::uint64_t key = pair_key(first, second);
    auto found = std::lower_bound(
        kerning_.begin(), kerning_.end(), key,
        [](const KerningPair &pair, std::uint64_t wanted) { return pair.pair < wanted; });
    return found != kerning_.end() && found->pair == key ? found->advance : 0.0f;
}

void layout_text(const FontMetrics &font, std::string_view text, Vec2 position, float size,
                 TextLayout &layout) {
    lay_out(font, text, position, size, &layout);
}

Vec2 measure_text(const FontMetrics &font, std::string_view text, float size) {
    return lay_out(font, text, {}, size, nullptr);
}

void TextBatch::set_font(const FontMetrics &metrics, const Texture &atlas) {
    metrics_ = &metrics;
    atlas_ = &atlas;
}

void text_sprites(const FontMetrics &font, const Texture &atlas, const TextLayout &layout,
                  float size, const Sprite &base, SpriteVector &sprites) {
    for (const GlyphQuad &quad : layout.quads) {
        if (quad.fallback) {
            // four untextured edges, so the box needs no glyph in the atlas
            const float edge = fallback_edge * size;
            const Vec2 half = {quad.size.x * 0.5f, quad.size.y * 0.5f};
            Sprite box = base;
            box.size = {quad.size.x, edge};
            box.position = {quad.position.x, quad.position.y - half.y + edge * 0.5f};
            sprites.push_back(box);
            box.position.y = quad.position.y + half.y - edge * 0.5f;
            sprites.push_back(box);
            box.size = {edge, quad.size.y};
            box.position = {quad.position.x - half.x + edge * 0.5f, quad.position.y};
            sprites.push_back(box);
            box.position.x = quad.position.x + half.x - edge * 0.5f;
            sprites.push_back(box);
            continue;
        }
        Sprite glyph = base;
        glyph.position = quad.position;
        glyph.size = quad.size;
        glyph.uv = quad.uv;
        glyph.texture = &atlas;
        glyph.shading = SpriteShading::Msdf;
        glyph.distance_range = font.distance_range();
        sprites.push_back(glyph);
    }
}

Vec2 TextBatch::draw(std::string_view text, Vec2 position, float size, const Color &color,
                     std::int32_t layer) {
    if (metrics_ == nullptr || metrics_->empty()) {
        return {};
    }
    layout_text(*metrics_, text, position, size, layout_);
    Sprite base;
    base.color = color;
    base.layer = layer;
    glyphs_.clear();
    text_sprites(*metrics_, *atlas_, layout_, size, base, glyphs_);
    for (const Sprite &glyph : glyphs_) {
        sprites_->draw(glyph);
    }
    return layout_.size;
}

} // namespace cogs::render
