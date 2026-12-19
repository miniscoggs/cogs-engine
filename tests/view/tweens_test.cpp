// GPU-free: tweens and timers on a view tree, advanced by hand.

#include "cogs/view/tweens.h"

#include <doctest/doctest.h>

#include <vector>

using cogs::view::Color;
using cogs::view::Easing;
using cogs::view::NodeHandle;
using cogs::view::TweenHandle;
using cogs::view::TweenProperty;
using cogs::view::Tweens;
using cogs::view::TweenTiming;
using cogs::view::Vec2;
using cogs::view::ViewRoot;
using cogs::view::ViewTree;

namespace {

constexpr Easing all_easings[] = {
    Easing::Linear,   Easing::QuadIn,     Easing::QuadOut,     Easing::QuadInOut, Easing::CubicIn,
    Easing::CubicOut, Easing::CubicInOut, Easing::BackIn,      Easing::BackOut,   Easing::BackInOut,
    Easing::BounceIn, Easing::BounceOut,  Easing::BounceInOut,
};

float x_of(const ViewTree &tree, NodeHandle node) { return tree.local_transform(node)->position.x; }

std::vector<TweenHandle> finished(const Tweens &tweens) {
    return {tweens.finished().begin(), tweens.finished().end()};
}

// Swallows stale-handle reports for the life of one test.
class QuietStaleHandles {
  public:
    QuietStaleHandles() { previous_ = cogs::set_stale_handle_reporter(ignore); }
    ~QuietStaleHandles() { cogs::set_stale_handle_reporter(previous_); }
    QuietStaleHandles(const QuietStaleHandles &) = delete;
    QuietStaleHandles &operator=(const QuietStaleHandles &) = delete;

  private:
    static void ignore(const cogs::StaleHandleReport &) {}

    cogs::StaleHandleReporter previous_;
};

} // namespace

TEST_CASE("every easing starts at 0 and ends at 1, with the expected shape between") {
    for (Easing easing : all_easings) {
        CAPTURE(static_cast<int>(easing));
        CHECK(cogs::view::ease(easing, 0.0f) == doctest::Approx(0.0f).epsilon(1e-5));
        CHECK(cogs::view::ease(easing, 1.0f) == doctest::Approx(1.0f).epsilon(1e-5));
        CHECK(cogs::view::ease(easing, -1.0f) == doctest::Approx(0.0f).epsilon(1e-5)); // clamped
        CHECK(cogs::view::ease(easing, 2.0f) == doctest::Approx(1.0f).epsilon(1e-5));
    }
    using cogs::view::ease;
    CHECK(ease(Easing::Linear, 0.3f) == doctest::Approx(0.3f));
    CHECK(ease(Easing::QuadIn, 0.5f) == doctest::Approx(0.25f));
    CHECK(ease(Easing::QuadOut, 0.5f) == doctest::Approx(0.75f));
    CHECK(ease(Easing::QuadInOut, 0.25f) == doctest::Approx(0.125f));
    CHECK(ease(Easing::CubicIn, 0.5f) == doctest::Approx(0.125f));
    CHECK(ease(Easing::CubicOut, 0.5f) == doctest::Approx(0.875f));
    for (Easing symmetric :
         {Easing::QuadInOut, Easing::CubicInOut, Easing::BackInOut, Easing::BounceInOut}) {
        CHECK(ease(symmetric, 0.5f) == doctest::Approx(0.5f));
    }
    CHECK(ease(Easing::BackIn, 0.2f) < 0.0f);  // pulls back before it goes
    CHECK(ease(Easing::BackOut, 0.8f) > 1.0f); // overshoots before it settles
    for (int step = 0; step <= 100; ++step) {
        const float t = static_cast<float>(step) / 100.0f;
        CHECK(ease(Easing::BounceOut, t) >= -1e-5f);
        CHECK(ease(Easing::BounceOut, t) <= 1.0f + 1e-5f);
        CHECK(ease(Easing::BounceIn, t) ==
              doctest::Approx(1.0f - ease(Easing::BounceOut, 1.0f - t)));
    }
    CHECK(ease(Easing::BounceOut, 1.0f / 2.75f) == doctest::Approx(1.0f)); // the first landing
}

TEST_CASE("a tween waits out its delay, eases to its target, then is reported once") {
    ViewTree tree;
    Tweens tweens;
    const NodeHandle node = tree.create(tree.root(ViewRoot::World));
    tree.set_position(node, {10.0f, 20.0f});
    const TweenHandle tween =
        tweens.move_to(tree, node, {110.0f, 220.0f}, {1.0f, 0.5f, Easing::Linear});
    REQUIRE_FALSE(tween.is_null());
    CHECK(tweens.active(tree, tween));

    tweens.update(tree, 0.25f);
    CHECK(x_of(tree, node) == doctest::Approx(10.0f));
    tree.set_position(node, {0.0f, 0.0f}); // moved before the delay ends: the tween starts here
    tweens.update(tree, 0.75f);            // half a second into the tween
    CHECK(x_of(tree, node) == doctest::Approx(55.0f));
    CHECK(tree.local_transform(node)->position.y == doctest::Approx(110.0f));
    CHECK(tweens.finished().empty());

    tweens.update(tree, 0.6f); // past the end: lands exactly on the target
    CHECK(x_of(tree, node) == 110.0f);
    CHECK(tree.local_transform(node)->position.y == 220.0f);
    CHECK(finished(tweens) == std::vector<TweenHandle>{tween});
    CHECK_FALSE(tweens.active(tree, tween));
    CHECK(tweens.size() == 0);

    tweens.update(tree, 1.0f);
    CHECK(tweens.finished().empty());
}

TEST_CASE("each property tweens, eased, and a zero duration jumps") {
    ViewTree tree;
    Tweens tweens;
    const NodeHandle sprite = tree.create(tree.root(ViewRoot::World));
    cogs::view::SpriteDrawable drawable;
    drawable.tint = {1.0, 1.0, 1.0, 1.0};
    tree.set_sprite(sprite, drawable);
    const NodeHandle text = tree.create(tree.root(ViewRoot::Screen));
    tree.set_text(text, {}, "hello");

    tweens.rotate_to(tree, sprite, 2.0f, {1.0f, 0.0f, Easing::QuadIn});
    tweens.scale_to(tree, sprite, {3.0f, 5.0f}, {1.0f});
    tweens.fade_to(tree, sprite, 0.0f, {1.0f});
    tweens.tint_to(tree, sprite, Color{0.0, 0.5, 1.0, 0.0}, {1.0f});
    tweens.tint_to(tree, text, Color{1.0, 0.0, 0.0, 1.0}, {0.0f});
    tweens.update(tree, 0.5f);

    CHECK(tree.local_transform(sprite)->rotation == doctest::Approx(0.5f)); // 2 x 0.25
    CHECK(tree.local_transform(sprite)->scale.x == doctest::Approx(2.0f));
    CHECK(tree.local_transform(sprite)->scale.y == doctest::Approx(3.0f));
    CHECK(*tree.opacity(sprite) == doctest::Approx(0.5f));
    const Color tint = *tree.tint(sprite);
    CHECK(tint.r == doctest::Approx(0.5));
    CHECK(tint.g == doctest::Approx(0.75));
    CHECK(tint.b == doctest::Approx(1.0));
    CHECK(tint.a == doctest::Approx(0.5));
    const Color text_colour = *tree.tint(text);
    CHECK(text_colour.g == 0.0);
    CHECK(text_colour.r == 1.0);
    CHECK(tweens.finished().size() == 1); // the text's jump
}

TEST_CASE("a new tween on the same property replaces the old one from where it had got to") {
    ViewTree tree;
    Tweens tweens;
    const NodeHandle node = tree.create(tree.root(ViewRoot::World));
    const TweenHandle first = tweens.move_to(tree, node, {100.0f, 0.0f}, {1.0f});
    const TweenHandle fade = tweens.fade_to(tree, node, 0.0f, {1.0f}); // another property: kept
    tweens.update(tree, 0.5f);
    REQUIRE(x_of(tree, node) == doctest::Approx(50.0f));

    const TweenHandle second = tweens.move_to(tree, node, {0.0f, 0.0f}, {1.0f});
    CHECK_FALSE(tweens.active(tree, first));
    CHECK(tweens.active(tree, fade));
    tweens.update(tree, 0.5f);
    CHECK(x_of(tree, node) == doctest::Approx(25.0f));
    CHECK(finished(tweens) == std::vector<TweenHandle>{fade});
    tweens.update(tree, 0.5f);
    CHECK(x_of(tree, node) == doctest::Approx(0.0f));
    CHECK(finished(tweens) == std::vector<TweenHandle>{second}); // never the replaced one
}

TEST_CASE("destroying a node cancels its tweens, which are never reported") {
    QuietStaleHandles quiet;
    ViewTree tree;
    Tweens tweens;
    const NodeHandle parent = tree.create(tree.root(ViewRoot::World));
    const NodeHandle child = tree.create(parent);
    const TweenHandle on_child = tweens.move_to(tree, child, {5.0f, 5.0f}, {0.5f});
    const TweenHandle on_parent = tweens.fade_to(tree, parent, 0.0f, {0.5f});
    const TweenHandle timer = tweens.timer(0.5f);
    tree.destroy(parent);
    CHECK_FALSE(tweens.active(tree, on_child));
    CHECK_FALSE(tweens.active(tree, on_parent));
    CHECK(tweens.active(tree, timer));

    tweens.update(tree, 1.0f);
    CHECK(finished(tweens) == std::vector<TweenHandle>{timer});
    CHECK(tweens.size() == 0);

    // a stale node gets no tween, and a node reusing the slot gets its own
    CHECK(tweens.move_to(tree, child, {1.0f, 1.0f}, {1.0f}).is_null());
    const NodeHandle reused = tree.create(tree.root(ViewRoot::World));
    const TweenHandle fresh = tweens.move_to(tree, reused, {4.0f, 0.0f}, {1.0f});
    tweens.update(tree, 1.0f);
    CHECK(finished(tweens) == std::vector<TweenHandle>{fresh});
    CHECK(x_of(tree, reused) == 4.0f);
}

TEST_CASE("timers finish after their time, reported in the order they were made") {
    ViewTree tree;
    Tweens tweens;
    const TweenHandle late = tweens.timer(0.3f);
    const TweenHandle early = tweens.timer(0.1f);
    const TweenHandle delayed = tweens.to(tree, tree.create(tree.root(ViewRoot::Screen)),
                                          TweenProperty::Opacity, {0.0f}, {0.0f, 0.2f});
    tweens.update(tree, 0.05f);
    CHECK(tweens.finished().empty());
    tweens.update(tree, 0.5f); // all three finish in one big step
    CHECK(finished(tweens) == std::vector<TweenHandle>{late, early, delayed});
}

TEST_CASE("cancelling stops a tween where it is, without reporting it") {
    QuietStaleHandles quiet;
    ViewTree tree;
    Tweens tweens;
    const NodeHandle node = tree.create(tree.root(ViewRoot::World));
    const TweenHandle move = tweens.move_to(tree, node, {10.0f, 0.0f}, {1.0f});
    const TweenHandle spin = tweens.rotate_to(tree, node, 1.0f, {1.0f});
    const TweenHandle timer = tweens.timer(1.0f);
    tweens.update(tree, 0.5f);
    CHECK(tweens.cancel(move));
    CHECK_FALSE(tweens.cancel(move)); // already gone
    tweens.cancel_node(node);
    CHECK_FALSE(tweens.active(tree, spin));
    CHECK(tweens.active(tree, timer));
    tweens.update(tree, 1.0f);
    CHECK(x_of(tree, node) == doctest::Approx(5.0f));
    CHECK(tree.local_transform(node)->rotation == doctest::Approx(0.5f));
    CHECK(finished(tweens) == std::vector<TweenHandle>{timer});
}
