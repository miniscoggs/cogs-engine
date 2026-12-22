#pragma once

#include "cogs/input/input.h"
#include "cogs/view/view_tree.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace cogs::view {

enum class UiDirection : std::uint8_t { Up, Down, Left, Right };

// A held direction repeats after the delay, then at the interval, in real seconds.
inline constexpr float navigate_repeat_delay = 0.4f;
inline constexpr float navigate_repeat_interval = 0.12f;

enum class UiEventType : std::uint8_t {
    Press,     // a pointer went down on the node, which has it until it is let go
    Release,   // and was let go, wherever it is by then
    Click,     // after Release, when that was over the node
    Enter,     // the mouse came over the node
    Leave,     // or left it
    DragStart, // the pressing pointer passed the drag threshold
    Drag,      // and moved on
    DragEnd,   // before Release
    Outside,   // a press landed outside the scope, which is the node
    Focus,
    Blur,
    Navigate, // `direction` was pressed or repeats
    Confirm,
    Cancel,
};

struct UiEvent {
    UiEventType type = UiEventType::Press;
    // Navigate, Confirm and Cancel go to the focused node, else to the top scope, else nowhere:
    // null.
    NodeHandle node;
    // for Press to Outside
    std::uint32_t pointer_id = input::mouse_pointer_id;
    bool is_touch = false;
    Vec2 pixel;
    UiDirection direction = UiDirection::Up; // for Navigate
};

// Decides which node of a ViewTree gets each pointer event and holds the one focused node. Only
// nodes in the tree's top_scope(), when there is one, take part. A pointer belongs from press to
// release to whoever had it at the press: the node hit, the UI (outside the scope) or the game.
class UiRouter {
  public:
    explicit UiRouter(ViewTree &tree) : tree_(tree) {}

    // Whether a press at a window pixel would be the UI's.
    bool claims(Vec2 pixel);
    // Routes a pointer event; false when it is the game's.
    bool pointer(const input::PointerEvent &event);
    // Follows changes to the tree: call before a frame's input. Focus leaves a node that can no
    // longer hold it, and the mouse at rest may be over another node.
    void refresh();

    // Focuses a node, or nothing for null; false when the node cannot take focus.
    bool set_focus(NodeHandle node);
    NodeHandle focused();
    // Focuses the nearest node in a direction, or the first when none is focused; false when there
    // is none.
    bool move_focus(UiDirection direction);
    // Whether to show where the focus is; the caller knows what the player used last.
    void set_focus_visible(bool visible) { focus_visible_ = visible; }
    bool focus_visible() const { return focus_visible_; }

    // A direction pressed or let go. The last one pressed repeats while held.
    void navigate(UiDirection direction, bool down);
    void confirm() { emit_to_focus(UiEventType::Confirm); }
    void cancel() { emit_to_focus(UiEventType::Cancel); }
    // Advances the repeat, by at most one event a call. A direction pressed since the last call
    // starts counting now.
    void update(float real_seconds);

    // What happened since clear_events(), in order.
    std::span<const UiEvent> events() const { return events_; }
    void clear_events() { events_.clear(); }

  private:
    struct Press {
        std::uint32_t pointer_id = 0;
        bool is_game = false;
        NodeHandle node; // null for the game's, or a press outside the scope
        input::PointerPosition start;
        bool dragging = false;
    };
    struct Target {
        NodeHandle node;      // the interactive node hit
        NodeHandle outside;   // the scope the point is outside of, when it hit nothing
        bool is_ui() const { return !node.is_null() || !outside.is_null(); }
    };

    Target target(Vec2 pixel);
    Press *find_press(std::uint32_t pointer_id);
    void update_hover();
    void set_hovered(NodeHandle node);
    void emit(UiEventType type, NodeHandle node, const input::PointerEvent &pointer);
    void emit(UiEventType type, NodeHandle node, UiDirection direction = UiDirection::Up);
    void emit_to_focus(UiEventType type, UiDirection direction = UiDirection::Up);

    ViewTree &tree_;
    std::vector<UiEvent> events_;
    std::vector<Press> presses_;
    std::optional<input::PointerPosition> mouse_; // nullopt until it moves, and after a touch
    NodeHandle hovered_;
    NodeHandle focused_;
    bool focus_visible_ = false;
    std::optional<UiDirection> held_direction_;
    bool held_is_new_ = false;
    float until_repeat_ = 0.0f;
};

} // namespace cogs::view
