#include "cogs/view/tweens.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cogs::view {

namespace {

// Penner's constants: the overshoot of Back, and the arcs of Bounce
constexpr float back_overshoot = 1.70158f;
constexpr float back_in_out_overshoot = back_overshoot * 1.525f;
constexpr float bounce_scale = 7.5625f;
constexpr float bounce_width = 2.75f;

float bounce_out(float t) {
    if (t < 1.0f / bounce_width) {
        return bounce_scale * t * t;
    }
    if (t < 2.0f / bounce_width) {
        t -= 1.5f / bounce_width;
        return bounce_scale * t * t + 0.75f;
    }
    if (t < 2.5f / bounce_width) {
        t -= 2.25f / bounce_width;
        return bounce_scale * t * t + 0.9375f;
    }
    t -= 2.625f / bounce_width;
    return bounce_scale * t * t + 0.984375f;
}

TweenValue read(const ViewTree &tree, NodeHandle node, TweenProperty property) {
    TweenValue value{};
    switch (property) {
    case TweenProperty::Position: {
        const Vec2 position = tree.local_transform(node)->position;
        value = {position.x, position.y, 0.0f, 0.0f};
        break;
    }
    case TweenProperty::Rotation:
        value[0] = tree.local_transform(node)->rotation;
        break;
    case TweenProperty::Scale: {
        const Vec2 scale = tree.local_transform(node)->scale;
        value = {scale.x, scale.y, 0.0f, 0.0f};
        break;
    }
    case TweenProperty::Opacity:
        value[0] = *tree.opacity(node);
        break;
    case TweenProperty::Tint: {
        const Color tint = *tree.tint(node);
        value = {static_cast<float>(tint.r), static_cast<float>(tint.g), static_cast<float>(tint.b),
                 static_cast<float>(tint.a)};
        break;
    }
    }
    return value;
}

void write(ViewTree &tree, NodeHandle node, TweenProperty property, const TweenValue &value) {
    switch (property) {
    case TweenProperty::Position:
        tree.set_position(node, {value[0], value[1]});
        break;
    case TweenProperty::Rotation:
        tree.set_rotation(node, value[0]);
        break;
    case TweenProperty::Scale:
        tree.set_scale(node, {value[0], value[1]});
        break;
    case TweenProperty::Opacity:
        tree.set_opacity(node, value[0]);
        break;
    case TweenProperty::Tint:
        tree.set_tint(node, {value[0], value[1], value[2], value[3]});
        break;
    }
}

} // namespace

float ease(Easing easing, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (easing) {
    case Easing::Linear:
        return t;
    case Easing::QuadIn:
        return t * t;
    case Easing::QuadOut:
        return 1.0f - (1.0f - t) * (1.0f - t);
    case Easing::QuadInOut:
        return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
    case Easing::CubicIn:
        return t * t * t;
    case Easing::CubicOut:
        return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    case Easing::CubicInOut:
        return t < 0.5f ? 4.0f * t * t * t : 1.0f - 4.0f * (1.0f - t) * (1.0f - t) * (1.0f - t);
    case Easing::BackIn:
        return t * t * ((back_overshoot + 1.0f) * t - back_overshoot);
    case Easing::BackOut: {
        const float u = t - 1.0f;
        return 1.0f + u * u * ((back_overshoot + 1.0f) * u + back_overshoot);
    }
    case Easing::BackInOut: {
        const float k = back_in_out_overshoot;
        if (t < 0.5f) {
            const float u = 2.0f * t;
            return 0.5f * u * u * ((k + 1.0f) * u - k);
        }
        const float u = 2.0f * t - 2.0f;
        return 0.5f * (u * u * ((k + 1.0f) * u + k) + 2.0f);
    }
    case Easing::BounceIn:
        return 1.0f - bounce_out(1.0f - t);
    case Easing::BounceOut:
        return bounce_out(t);
    case Easing::BounceInOut:
        return t < 0.5f ? 0.5f * (1.0f - bounce_out(1.0f - 2.0f * t))
                        : 0.5f * (1.0f + bounce_out(2.0f * t - 1.0f));
    }
    return t;
}

Tweens::Tweens()
    : tweens_(memory::allocator(MemCategory::scenes)),
      by_property_(StdAllocator<std::pair<const std::uint64_t, TweenHandle>>(MemCategory::scenes)),
      finished_(StdAllocator<TweenHandle>(MemCategory::scenes)),
      scratch_(StdAllocator<TweenHandle>(MemCategory::scenes)),
      done_(StdAllocator<std::pair<std::uint64_t, TweenHandle>>(MemCategory::scenes)) {}

// a live node owns its slot index, so the index and the property pick out one tween
std::uint64_t Tweens::key(NodeHandle node, TweenProperty property) {
    return (static_cast<std::uint64_t>(node.index()) << 8) | static_cast<std::uint64_t>(property);
}

TweenHandle Tweens::to(ViewTree &tree, NodeHandle node, TweenProperty property, TweenValue target,
                       const TweenTiming &timing) {
    if (!tree.local_transform(node)) { // reports a stale handle
        return {};
    }
    Tween tween;
    tween.node = node;
    tween.property = property;
    tween.target = target;
    tween.timing = timing;
    tween.order = next_order_++;
    const TweenHandle handle = tweens_.insert(tween);
    auto [found, inserted] = by_property_.try_emplace(key(node, property), handle);
    if (!inserted) {
        tweens_.erase(found->second); // replaced; may be stale already, after its node died
        found->second = handle;
    }
    return handle;
}

TweenHandle Tweens::tint_to(ViewTree &tree, NodeHandle node, Color target,
                            const TweenTiming &timing) {
    return to(tree, node, TweenProperty::Tint,
              {static_cast<float>(target.r), static_cast<float>(target.g),
               static_cast<float>(target.b), static_cast<float>(target.a)},
              timing);
}

TweenHandle Tweens::timer(float seconds) {
    Tween tween;
    tween.timing.duration = seconds;
    tween.order = next_order_++;
    return tweens_.insert(tween);
}

void Tweens::erase(TweenHandle handle) {
    const Tween &tween = *tweens_.get(handle);
    if (!tween.node.is_null()) {
        auto found = by_property_.find(key(tween.node, tween.property));
        if (found != by_property_.end() && found->second == handle) {
            by_property_.erase(found);
        }
    }
    tweens_.erase(handle);
}

bool Tweens::cancel(TweenHandle tween) {
    if (tweens_.get(tween) == nullptr) { // reports a stale handle
        return false;
    }
    erase(tween);
    return true;
}

void Tweens::cancel_node(NodeHandle node) {
    scratch_.clear();
    for (std::size_t index = 0; index < tweens_.size(); ++index) {
        if (tweens_.begin()[index].node == node) {
            scratch_.push_back(tweens_.handle_at(index));
        }
    }
    for (TweenHandle tween : scratch_) {
        erase(tween);
    }
}

bool Tweens::active(const ViewTree &tree, TweenHandle tween) const {
    if (!tweens_.contains(tween)) {
        return false;
    }
    const NodeHandle node = tweens_.get(tween)->node;
    return node.is_null() || tree.contains(node);
}

void Tweens::update(ViewTree &tree, float real_seconds) {
    finished_.clear();
    scratch_.clear(); // tweens to erase: finished, or their node destroyed
    done_.clear();
    for (std::size_t index = 0; index < tweens_.size(); ++index) {
        Tween &tween = tweens_.begin()[index];
        const TweenHandle handle = tweens_.handle_at(index);
        const bool timer = tween.node.is_null();
        if (!timer && !tree.contains(tween.node)) {
            scratch_.push_back(handle); // cancelled with its node
            continue;
        }
        tween.elapsed += real_seconds;
        const float running = tween.elapsed - tween.timing.delay;
        if (running < 0.0f) {
            continue;
        }
        if (!timer && !tween.started) {
            tween.from = read(tree, tween.node, tween.property);
            tween.started = true;
        }
        const bool complete = running >= tween.timing.duration;
        if (!timer) {
            const float eased =
                complete ? 1.0f : ease(tween.timing.easing, running / tween.timing.duration);
            TweenValue value;
            for (std::size_t component = 0; component < value.size(); ++component) {
                value[component] = tween.from[component] +
                                   (tween.target[component] - tween.from[component]) * eased;
            }
            write(tree, tween.node, tween.property, value);
        }
        if (complete) {
            scratch_.push_back(handle);
            done_.emplace_back(tween.order, handle);
        }
    }
    for (TweenHandle tween : scratch_) {
        erase(tween);
    }
    std::sort(done_.begin(), done_.end(),
              [](const auto &left, const auto &right) { return left.first < right.first; });
    for (const auto &[order, tween] : done_) {
        finished_.push_back(tween);
    }
}

} // namespace cogs::view
