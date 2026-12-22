#pragma once

#include "cogs/render/sprite_batch.h"

#include <cstdint>
#include <limits>
#include <optional>

namespace cogs::view {

enum class HorizontalAnchor : std::uint8_t { Left, Centre, Right };
enum class VerticalAnchor : std::uint8_t { Top, Middle, Bottom };

// How far along a length an anchor is: 0, a half or 1.
constexpr float anchor_fraction(HorizontalAnchor anchor) {
    return static_cast<float>(anchor) * 0.5f;
}
constexpr float anchor_fraction(VerticalAnchor anchor) { return static_cast<float>(anchor) * 0.5f; }

struct EdgeInsets {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    bool operator==(const EdgeInsets &) const = default;
};

enum class LayoutDirection : std::uint8_t { Row, Column };

// A width or height: around the children or the text, a share of the space the siblings leave, a
// number of dp, or a percentage of the parent's inside (its size less padding and gaps).
struct LayoutLength {
    enum class Kind : std::uint8_t { Fit, Grow, Fixed, Percent };

    Kind kind = Kind::Fit;
    float value = 0.0f; // dp or 0 to 100

    static constexpr LayoutLength fit() { return {}; }
    static constexpr LayoutLength grow() { return {Kind::Grow, 0.0f}; }
    static constexpr LayoutLength fixed(float dp) { return {Kind::Fixed, dp}; }
    static constexpr LayoutLength percent(float value) { return {Kind::Percent, value}; }

    bool operator==(const LayoutLength &) const = default;
};

// One of nine points of a box.
struct LayoutPoint {
    HorizontalAnchor horizontal = HorizontalAnchor::Left;
    VerticalAnchor vertical = VerticalAnchor::Top;

    bool operator==(const LayoutPoint &) const = default;
};

// How a node is laid out: see ViewTree::set_layout().
struct LayoutStyle {
    static constexpr float unlimited = std::numeric_limits<float>::infinity();

    LayoutDirection direction = LayoutDirection::Column; // the way the children follow each other
    EdgeInsets padding;                                  // rounded to whole dp, as is `gap`
    float gap = 0.0f;                                    // between children
    LayoutLength width;
    LayoutLength height;
    // these limit every kind of length but a percentage of a parent
    float min_width = 0.0f;
    float max_width = unlimited;
    float min_height = 0.0f;
    float max_height = unlimited;
    // where the children sit in the space they leave
    HorizontalAnchor align_x = HorizontalAnchor::Left;
    VerticalAnchor align_y = VerticalAnchor::Top;

    // For a layout root only: `pivot` of its box goes `offset` dp from `anchor` of the safe area,
    // or of the whole window with `edge_to_edge`.
    LayoutPoint anchor;
    std::optional<LayoutPoint> pivot; // the same point as `anchor` when not set
    render::Vec2 offset;
    bool edge_to_edge = false;

    bool operator==(const LayoutStyle &) const = default;
};

} // namespace cogs::view
