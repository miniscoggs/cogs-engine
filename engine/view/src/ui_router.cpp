#include "cogs/view/ui_router.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace cogs::view {

namespace {

// A box along the axis of a focus move, turned so that the move is always towards larger numbers,
// and across it.
struct MoveSpan {
    float near_edge;
    float far_edge;
    float cross_low;
    float cross_high;
};

MoveSpan move_span(const Rect &box, UiDirection direction) {
    const float left = box.position.x;
    const float top = box.position.y;
    const float right = left + box.size.x;
    const float bottom = top + box.size.y;
    switch (direction) {
    case UiDirection::Up:
        return {-bottom, -top, left, right};
    case UiDirection::Down:
        return {top, bottom, left, right};
    case UiDirection::Left:
        return {-right, -left, top, bottom};
    case UiDirection::Right:
        break;
    }
    return {left, right, top, bottom};
}

// How good a box is as the next focus, lowest first. Sideways, a box level with the current one
// beats any other; then distance counts, along the move far more than across it, so that a move
// down goes to the next row before a better aligned one beyond it.
using MoveCost = std::tuple<bool, float, float>;

std::optional<MoveCost> move_cost(const MoveSpan &from, const MoveSpan &to, bool sideways) {
    if (to.near_edge <= from.near_edge || to.far_edge <= from.far_edge) {
        return std::nullopt; // not in that direction
    }
    constexpr float along_weight = 13.0f; // of the squared distances
    const float along = std::max(to.near_edge - from.far_edge, 0.0f);
    const float across =
        std::max({to.cross_low - from.cross_high, from.cross_low - to.cross_high, 0.0f});
    const bool level = to.cross_low < from.cross_high && from.cross_low < to.cross_high;
    const float off_centre =
        std::abs((to.cross_low + to.cross_high) - (from.cross_low + from.cross_high));
    return MoveCost{sideways && !level, along_weight * along * along + across * across, off_centre};
}

} // namespace

UiRouter::Target UiRouter::target(Vec2 pixel) {
    const NodeHandle scope = tree_.top_scope();
    Target result;
    result.node = tree_.hit_test(scope, pixel);
    if (result.node.is_null() && !scope.is_null() && !tree_.covers(scope, pixel)) {
        result.outside = scope;
    }
    return result;
}

bool UiRouter::claims(Vec2 pixel) { return target(pixel).is_ui(); }

UiRouter::Press *UiRouter::find_press(std::uint32_t pointer_id) {
    auto found = std::find_if(presses_.begin(), presses_.end(), [pointer_id](const Press &press) {
        return press.pointer_id == pointer_id;
    });
    return found != presses_.end() ? &*found : nullptr;
}

bool UiRouter::pointer(const input::PointerEvent &event) {
    const Vec2 pixel = {event.position.x, event.position.y};
    if (event.is_touch) {
        mouse_.reset(); // else the place the mouse was left stays hovered
    } else {
        mouse_ = event.position;
    }
    Press *press = find_press(event.id);
    switch (event.kind) {
    case input::PointerKind::Down: {
        update_hover(); // so Enter comes before Press
        const Target hit = target(pixel);
        if (press == nullptr) {
            press = &presses_.emplace_back();
        }
        *press = {event.id, !hit.is_ui(), hit.node, event.position, false};
        if (!hit.node.is_null()) {
            emit(UiEventType::Press, hit.node, event);
        } else if (!hit.outside.is_null()) {
            emit(UiEventType::Outside, hit.outside, event);
        }
        return hit.is_ui();
    }
    case input::PointerKind::Move:
        update_hover();
        if (press == nullptr) {
            return claims(pixel);
        }
        if (press->dragging) {
            emit(UiEventType::Drag, press->node, event);
        } else if (!press->node.is_null() &&
                   input::past_drag_threshold(press->start, event.position)) {
            press->dragging = true;
            emit(UiEventType::DragStart, press->node, event);
        }
        return !press->is_game;
    case input::PointerKind::Up: {
        if (press == nullptr) {
            return false; // pressed before this router was made, eg by a hot reload
        }
        const Press released = *press;
        *press = presses_.back();
        presses_.pop_back();
        if (released.dragging) {
            emit(UiEventType::DragEnd, released.node, event);
        }
        emit(UiEventType::Release, released.node, event);
        if (!event.cancelled && !released.node.is_null() && target(pixel).node == released.node) {
            emit(UiEventType::Click, released.node, event);
        }
        update_hover();
        return !released.is_game;
    }
    }
    return false;
}

void UiRouter::refresh() {
    update_hover();
    focused();
}

void UiRouter::update_hover() {
    if (!mouse_) {
        set_hovered({});
        return;
    }
    NodeHandle over = target({mouse_->x, mouse_->y}).node;
    const Press *press = find_press(input::mouse_pointer_id);
    if (press != nullptr && press->node != over) {
        over = {}; // while pressed, the mouse is over nothing but the node it pressed
    }
    set_hovered(over);
}

void UiRouter::set_hovered(NodeHandle node) {
    if (node == hovered_) {
        return;
    }
    input::PointerEvent pointer;
    pointer.position = mouse_.value_or(input::PointerPosition{});
    emit(UiEventType::Leave, hovered_, pointer);
    hovered_ = node;
    emit(UiEventType::Enter, hovered_, pointer);
}

bool UiRouter::set_focus(NodeHandle node) {
    if (!node.is_null() && !tree_.can_focus(tree_.top_scope(), node)) {
        return false;
    }
    if (node != focused_) {
        emit(UiEventType::Blur, focused_);
        focused_ = node;
        emit(UiEventType::Focus, focused_);
    }
    return true;
}

NodeHandle UiRouter::focused() {
    if (!focused_.is_null() && !tree_.can_focus(tree_.top_scope(), focused_)) {
        set_focus({});
    }
    return focused_;
}

bool UiRouter::move_focus(UiDirection direction) {
    const NodeHandle current = focused();
    const std::vector<ViewTree::FocusBox> boxes = tree_.focus_boxes(tree_.top_scope());
    const auto from = std::find_if(boxes.begin(), boxes.end(), [current](const auto &box) {
        return box.node == current;
    });
    if (from == boxes.end()) {
        return !boxes.empty() && set_focus(boxes.front().node);
    }
    const bool sideways = direction == UiDirection::Left || direction == UiDirection::Right;
    const MoveSpan from_span = move_span(from->bounds, direction);
    NodeHandle best;
    std::optional<MoveCost> best_cost;
    for (const ViewTree::FocusBox &box : boxes) {
        const std::optional<MoveCost> cost =
            move_cost(from_span, move_span(box.bounds, direction), sideways);
        if (cost && (!best_cost || *cost < *best_cost)) {
            best = box.node;
            best_cost = cost;
        }
    }
    return !best.is_null() && set_focus(best);
}

void UiRouter::navigate(UiDirection direction, bool down) {
    if (down) {
        held_direction_ = direction;
        held_is_new_ = true;
        until_repeat_ = navigate_repeat_delay;
        emit_to_focus(UiEventType::Navigate, direction);
    } else if (held_direction_ == direction) {
        held_direction_.reset();
    }
}

void UiRouter::update(float real_seconds) {
    if (!held_direction_) {
        return;
    }
    if (held_is_new_) {
        held_is_new_ = false;
        return;
    }
    until_repeat_ -= real_seconds;
    if (until_repeat_ <= 0.0f) {
        until_repeat_ += navigate_repeat_interval;
        if (until_repeat_ <= 0.0f) { // a slow frame: the repeats it missed are dropped
            until_repeat_ = navigate_repeat_interval;
        }
        emit_to_focus(UiEventType::Navigate, *held_direction_);
    }
}

void UiRouter::emit(UiEventType type, NodeHandle node, const input::PointerEvent &pointer) {
    if (tree_.contains(node)) {
        events_.push_back({type, node, pointer.id, pointer.is_touch,
                           {pointer.position.x, pointer.position.y}, UiDirection::Up});
    }
}

void UiRouter::emit(UiEventType type, NodeHandle node, UiDirection direction) {
    if (tree_.contains(node)) {
        UiEvent event;
        event.type = type;
        event.node = node;
        event.direction = direction;
        events_.push_back(event);
    }
}

void UiRouter::emit_to_focus(UiEventType type, UiDirection direction) {
    UiEvent event;
    event.type = type;
    event.node = focused();
    if (event.node.is_null()) {
        event.node = tree_.top_scope();
    }
    event.direction = direction;
    events_.push_back(event);
}

} // namespace cogs::view
