#pragma once

#include "cogs/core/handle.h"
#include "cogs/core/memory.h"
#include "cogs/core/slot_map.h"
#include "cogs/view/view_tree.h"

#include <array>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cogs::view {

struct TweenTag;
using TweenHandle = Handle<TweenTag>;

// What a tween animates on its node. Tint is a sprite's tint or a text's colour.
enum class TweenProperty : std::uint8_t { Position, Rotation, Scale, Opacity, Tint };

enum class Easing : std::uint8_t {
    Linear,
    QuadIn,
    QuadOut,
    QuadInOut,
    CubicIn,
    CubicOut,
    CubicInOut,
    BackIn,
    BackOut,
    BackInOut,
    BounceIn,
    BounceOut,
    BounceInOut,
};

// Eased progress for `t` in [0, 1]: 0 at 0 and 1 at 1, though Back overshoots in between.
float ease(Easing easing, float t);

// Up to four components: x, y for a position or scale; one for rotation or opacity; r, g, b, a
// for a tint.
using TweenValue = std::array<float, 4>;

struct TweenTiming {
    float duration = 0.0f; // seconds; 0 jumps to the target once the delay is over
    float delay = 0.0f;    // seconds before the tween starts
    Easing easing = Easing::Linear;
};

// Animates view nodes towards targets, advanced by real time so pausing the game does not freeze
// the view. A tween takes its starting value from the node when its delay ends. A new tween on a
// node's property replaces the one already there, starting from wherever that one had got to.
// Destroying a node cancels its tweens; cancelled tweens are never reported as finished.
class Tweens {
  public:
    Tweens();

    // Null, having reported the stale handle, when the node is stale.
    TweenHandle to(ViewTree &tree, NodeHandle node, TweenProperty property, TweenValue target,
                   const TweenTiming &timing);
    TweenHandle move_to(ViewTree &tree, NodeHandle node, Vec2 target, const TweenTiming &timing) {
        return to(tree, node, TweenProperty::Position, {target.x, target.y, 0.0f, 0.0f}, timing);
    }
    TweenHandle rotate_to(ViewTree &tree, NodeHandle node, float target,
                          const TweenTiming &timing) {
        return to(tree, node, TweenProperty::Rotation, {target, 0.0f, 0.0f, 0.0f}, timing);
    }
    TweenHandle scale_to(ViewTree &tree, NodeHandle node, Vec2 target, const TweenTiming &timing) {
        return to(tree, node, TweenProperty::Scale, {target.x, target.y, 0.0f, 0.0f}, timing);
    }
    TweenHandle fade_to(ViewTree &tree, NodeHandle node, float target, const TweenTiming &timing) {
        return to(tree, node, TweenProperty::Opacity, {target, 0.0f, 0.0f, 0.0f}, timing);
    }
    TweenHandle tint_to(ViewTree &tree, NodeHandle node, Color target, const TweenTiming &timing);

    // A tween with no node or target: finishes after `seconds`.
    TweenHandle timer(float seconds);

    // False for a stale handle; a cancelled tween is not reported as finished.
    bool cancel(TweenHandle tween);
    void cancel_node(NodeHandle node);

    // Running or waiting out its delay, with its node still alive.
    bool active(const ViewTree &tree, TweenHandle tween) const;
    std::size_t size() const { return tweens_.size(); } // including any whose node has gone

    // Advances every tween by `real_seconds`, applying values to the tree. The tweens that
    // finished in this call are then in finished(), in the order they were created.
    void update(ViewTree &tree, float real_seconds);
    const std::vector<TweenHandle, StdAllocator<TweenHandle>> &finished() const {
        return finished_;
    }

  private:
    struct Tween {
        NodeHandle node; // null for a timer
        TweenProperty property = TweenProperty::Position;
        TweenValue from{};
        TweenValue target{};
        TweenTiming timing;
        float elapsed = 0.0f;
        std::uint64_t order = 0; // creation order, for reporting
        bool started = false;
    };

    static std::uint64_t key(NodeHandle node, TweenProperty property);
    void erase(TweenHandle tween);

    SlotMap<Tween, TweenTag> tweens_;
    // node and property to the tween animating it
    std::unordered_map<std::uint64_t, TweenHandle, std::hash<std::uint64_t>,
                       std::equal_to<std::uint64_t>,
                       StdAllocator<std::pair<const std::uint64_t, TweenHandle>>>
        by_property_;
    std::uint64_t next_order_ = 0;
    // reused from call to call
    std::vector<TweenHandle, StdAllocator<TweenHandle>> finished_;
    std::vector<TweenHandle, StdAllocator<TweenHandle>> scratch_;
    std::vector<std::pair<std::uint64_t, TweenHandle>,
                StdAllocator<std::pair<std::uint64_t, TweenHandle>>>
        done_; // finished this update, with their creation order
};

} // namespace cogs::view
