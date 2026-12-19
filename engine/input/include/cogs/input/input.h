#pragma once

#include <SDL3/SDL_events.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cogs::input {

// An index into an ActionMap, looked up once by name (eg in App::init) and used every tick.
using ActionId = std::uint32_t;
inline constexpr ActionId no_action = 0xFFFFFFFFu; // queries on it report nothing

// What drives an action. A source is "down" while:
enum class InputSource : std::uint8_t {
    Key,         // the key with scancode `code` is held
    MouseButton, // the mouse button `code` (SDL_BUTTON_LEFT, ...) is held
    Touch,       // any finger is on the screen
    PointerDrag, // any pressed pointer has moved more than drag_threshold_pixels from where it went
                 // down
};

inline constexpr float drag_threshold_pixels = 4.0f; // so a jittery tap is not a drag

// One row of a binding table: `action` is held while any of its sources is down.
struct Binding {
    std::string_view action;
    InputSource source = InputSource::Key;
    std::uint32_t code = 0; // SDL_Scancode for Key, button for MouseButton, unused otherwise
};

// Named actions and the sources bound to them; ids follow first-mention order.
class ActionMap {
  public:
    ActionMap() = default;
    explicit ActionMap(std::span<const Binding> table);

    ActionId add(std::string_view name);        // the existing id if the name is already there
    void bind(const Binding &binding);          // adds the action if it is new
    ActionId find(std::string_view name) const; // no_action if absent

    std::size_t action_count() const { return names_.size(); }
    std::string_view name(ActionId action) const; // empty for an unknown id

    struct Entry {
        ActionId action;
        InputSource source;
        std::uint32_t code;
    };
    std::span<const Entry> bindings() const { return bindings_; }

  private:
    std::vector<std::string> names_;
    std::vector<Entry> bindings_;
};

// confirm (Space, Enter, keypad Enter, a touch), cancel (Backspace), pointer_press (left button,
// a touch), pointer_drag, quit (Escape)
ActionMap default_action_map();

// pressed / released are edges since the last frame (both set when an action went down and up in
// between); held is the state at the end of the frame
struct ActionState {
    bool pressed = false;
    bool held = false;
    bool released = false;
};

enum class PointerKind : std::uint8_t { Down, Move, Up };

struct PointerPosition {
    float x = 0.0f; // window pixels from the top left, as the renderer's surface
    float y = 0.0f;
};

inline constexpr std::uint32_t mouse_pointer_id = 0; // touches count up from 1

struct PointerEvent {
    std::uint32_t id = mouse_pointer_id; // stable while a finger stays down, then reused
    PointerKind kind = PointerKind::Move;
    PointerPosition position;
    bool is_touch = false;
};

// One entry of InputFrame::events(): an action's edge or a pointer event.
struct InputEvent {
    enum class Kind : std::uint8_t { ActionPressed, ActionReleased, Pointer };
    Kind kind = Kind::Pointer;
    ActionId action = no_action; // for the action kinds
    std::uint32_t pointer = 0;   // for Pointer, an index into InputFrame::pointer_events()
};

// Everything input did since the last frame: built by Input once per frame, read by the app.
class InputFrame {
  public:
    ActionState action(ActionId action) const;
    bool pressed(ActionId action) const { return this->action(action).pressed; }
    bool held(ActionId action) const { return this->action(action).held; }
    bool released(ActionId action) const { return this->action(action).released; }
    // in arrival order; a pointer's consecutive moves within a frame are merged into the last
    std::span<const PointerEvent> pointer_events() const { return pointer_events_; }
    // Action edges and pointer events together, in arrival order. A merged pointer move keeps the
    // place of the first move it absorbed.
    std::span<const InputEvent> events() const { return events_; }

    // Keeps held states and drops edges and pointer events, so a second tick does not see them.
    void clear_edges();

  private:
    friend class Input;

    std::vector<ActionState> actions_;
    std::vector<PointerEvent> pointer_events_;
    std::vector<InputEvent> events_;
};

// Turns SDL events into one InputFrame per frame. The mouse SDL synthesises from a touch or a pen
// (and the touch from the mouse) is dropped, so one tap is one pointer; a pen arrives as a touch.
class Input {
  public:
    explicit Input(ActionMap map = default_action_map());

    void set_action_map(ActionMap map); // releases everything held, without edges
    const ActionMap &action_map() const { return map_; }

    // how SDL's window coordinates map to pixels; mouse events arrive in window coordinates and
    // touches normalised to the window
    void set_pointer_space(float width_pixels, float height_pixels, float pixel_density);

    void handle_event(const SDL_Event &event);
    // Moves everything since the last call into `frame`, reusing its storage.
    void end_frame(InputFrame &frame);

  private:
    struct PointerState {
        bool down = false;
        bool dragging = false;
        PointerPosition start;
    };
    struct Touch {
        SDL_TouchID touch = 0;
        SDL_FingerID finger = 0;
        std::uint32_t id = 0;
        PointerState state;
    };

    void reset_sources();
    void update_actions();
    bool source_down(const ActionMap::Entry &binding) const;
    void pointer_event(std::uint32_t id, PointerKind kind, PointerPosition position, bool is_touch,
                       PointerState &state);
    Touch *find_touch(SDL_TouchID touch, SDL_FingerID finger);
    std::uint32_t free_touch_id() const;

    ActionMap map_;
    InputFrame pending_;
    std::array<bool, SDL_SCANCODE_COUNT> keys_{};
    std::uint32_t mouse_buttons_ = 0; // bit n-1 for button n
    PointerState mouse_;
    std::vector<Touch> touches_;
    float width_pixels_ = 0.0f;
    float height_pixels_ = 0.0f;
    float pixel_density_ = 1.0f;
};

} // namespace cogs::input
