#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cogs::input {

// An index into an ActionMap, looked up once by name (eg in App::init) and used every tick.
using ActionId = std::uint32_t;
inline constexpr ActionId no_action = 0xFFFFFFFFu; // queries on it report nothing

// An index into an ActionMap's contexts: groups of bindings switched on and off together, eg a
// menu's and the gameplay's.
using ContextId = std::uint32_t;
inline constexpr ContextId always_context = 0; // the unnamed context, active whatever is set

// What drives an action. A source is "down" while:
enum class InputSource : std::uint8_t {
    Key,         // the key with scancode `code` is held
    MouseButton, // the mouse button `code` (SDL_BUTTON_LEFT, ...) is held
    Touch,       // any finger is on the screen
    PointerDrag, // any pressed pointer has moved more than drag_threshold_pixels from where it went
                 // down
    GamepadButton,       // the active pad's button `code` (an SDL_GamepadButton) is held
    GamepadAxisPositive, // the active pad's axis `code` (an SDL_GamepadAxis) is pushed right, down
                         // or, for a trigger, in
    GamepadAxisNegative, // the same axis pushed left or up
};

inline constexpr float drag_threshold_pixels = 4.0f; // so a jittery tap is not a drag

// How far an axis goes, of 1, to count as pushed, and how far back to count as let go: apart, so
// a stick resting near the threshold does not chatter.
inline constexpr float axis_press_threshold = 0.5f;
inline constexpr float axis_release_threshold = 0.4f;

// The physical half of a binding; binding_names.h turns it into text and labels.
struct BindingSource {
    InputSource source = InputSource::Key;
    std::uint32_t code = 0;
    bool operator==(const BindingSource &) const = default;
};

// One row of a binding table: `action` is held while any of its sources in an active context is
// down.
struct Binding {
    std::string_view action;
    InputSource source = InputSource::Key;
    std::uint32_t code = 0;        // SDL_Scancode for Key, button for MouseButton, see InputSource
    std::string_view context = {}; // empty for always_context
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
    std::string_view context_name(ContextId context) const;

    struct Entry {
        ActionId action;
        InputSource source;
        std::uint32_t code;
        ContextId context;
    };
    std::span<const Entry> bindings() const { return bindings_; }

  private:
    std::vector<std::string> names_;
    std::vector<std::string> contexts_ = {std::string()}; // always_context first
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

// Whether a pointer that went down at `start` has moved far enough to be dragging.
bool past_drag_threshold(PointerPosition start, PointerPosition position);

inline constexpr std::uint32_t mouse_pointer_id = 0; // touches count up from 1

struct PointerEvent {
    std::uint32_t id = mouse_pointer_id; // stable while a finger stays down, then reused
    PointerKind kind = PointerKind::Move;
    PointerPosition position;
    bool is_touch = false;
    bool cancelled = false; // an Up the system forced, eg its own gesture took the finger
};

// What the player used last; a pen counts as a touch.
enum class InputDevice : std::uint8_t { KeyboardMouse, Touch, Controller };

// One entry of InputFrame::events().
struct InputEvent {
    enum class Kind : std::uint8_t {
        ActionPressed,
        ActionReleased,
        Pointer,
        DeviceChanged,       // the player picked up `device`
        Captured,            // `captured` ended a capture
        GamepadConnected,    // any pad
        GamepadDisconnected, // the active pad only, after the releases of what it held
    };
    Kind kind = Kind::Pointer;
    ActionId action = no_action; // for the action kinds
    std::uint32_t pointer = 0;   // for Pointer, an index into InputFrame::pointer_events()
    InputDevice device = InputDevice::KeyboardMouse; // for DeviceChanged
    BindingSource captured = {};                     // for Captured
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
    // Everything in arrival order. A merged pointer move keeps the place of the first move it
    // absorbed.
    std::span<const InputEvent> events() const { return events_; }
    // Whether the player last used a pointer rather than a key or a controller.
    bool pointer_used_last() const { return pointer_used_last_; }

    // Keeps held states and drops edges and events, so a second tick does not see them.
    void clear_edges();

  private:
    friend class Input;

    std::vector<ActionState> actions_;
    std::vector<PointerEvent> pointer_events_;
    std::vector<InputEvent> events_;
    bool pointer_used_last_ = true;
};

// Which presses a capture takes; the other device's keep working, eg to press Cancel.
enum class CaptureDevice : std::uint8_t { Any, Keyboard, Controller };

// Turns SDL events into one InputFrame per frame. A source already down when its binding becomes
// live (a new map, a context switched on, a finished capture) counts only once let go and pressed
// again, so the press that opened a menu does nothing in it. Of several pads, only the active one,
// the last to produce input, drives actions. The mouse SDL synthesises from a touch or a pen
// (and the touch from the mouse) is dropped, so one tap is one pointer; a pen arrives as a touch.
class Input {
  public:
    explicit Input(ActionMap map = default_action_map());

    void set_action_map(ActionMap map); // releases everything held, without edges
    const ActionMap &action_map() const { return map_; }

    // The named contexts whose bindings work, besides always_context; kept when the map is
    // replaced. Actions left with no active binding let go without an edge.
    void set_active_contexts(std::span<const std::string_view> names);

    // The next key press, button press or axis push arrives as a Captured event and drives no
    // action. Mouse and touch work on.
    void begin_capture(CaptureDevice device = CaptureDevice::Any);
    void cancel_capture() { capturing_ = false; }
    bool capturing() const { return capturing_; }

    InputDevice device() const { return device_; }
    // binding_label() for the active pad, or for any open one before a pad is used
    std::string label(const BindingSource &source) const;

    // how SDL's window coordinates map to pixels; mouse events arrive in window coordinates and
    // touches normalised to the window
    void set_pointer_space(float width_pixels, float height_pixels, float pixel_density);

    // Asked at every mouse button and finger press whether something over the game, eg a button of
    // its UI, takes it. A press taken drives no action until it is let go; its pointer events
    // still arrive.
    using PointerClaim = std::function<bool(PointerPosition)>;
    void set_pointer_claim(PointerClaim claim) { pointer_claim_ = std::move(claim); }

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
        bool claimed = false; // see set_pointer_claim()
    };

    struct GamepadCloser {
        void operator()(SDL_Gamepad *gamepad) const { SDL_CloseGamepad(gamepad); }
    };
    struct Pad {
        SDL_JoystickID id = 0;
        std::unique_ptr<SDL_Gamepad, GamepadCloser> handle; // null for a simulated pad
        std::uint32_t buttons = 0;                          // bit n for button n
        std::uint32_t pushed_positive = 0;                  // bit n for axis n
        std::uint32_t pushed_negative = 0;
    };
    struct BindingState {     // of the map's binding at the same index
        bool active = false;  // its context is
        bool blocked = false; // until its source is let go
    };

    void update_bindings_active();
    bool action_down(ActionId action) const;
    void update_actions();
    void use_device(InputDevice device, bool pointer);
    bool claims(PointerPosition position) const;
    void capture_press(const BindingSource &source);
    Pad *find_pad(SDL_JoystickID id);
    const Pad *find_pad(SDL_JoystickID id) const;
    Pad &add_pad(SDL_JoystickID id, SDL_Gamepad *handle);
    void remove_pad(SDL_JoystickID id);
    void pad_button(SDL_JoystickID id, std::uint32_t button, bool down);
    void pad_axis(SDL_JoystickID id, std::uint32_t axis, float value);
    bool source_down(const ActionMap::Entry &binding) const;
    void pointer_event(std::uint32_t id, PointerKind kind, PointerPosition position, bool is_touch,
                       PointerState &state, bool cancelled = false);
    Touch *find_touch(SDL_TouchID touch, SDL_FingerID finger);
    std::uint32_t free_touch_id() const;

    ActionMap map_;
    std::vector<BindingState> binding_states_;
    std::vector<std::string> active_contexts_;
    InputFrame pending_;
    std::array<bool, SDL_SCANCODE_COUNT> keys_{};
    std::uint32_t mouse_buttons_ = 0; // bit n-1 for button n
    std::uint32_t claimed_mouse_buttons_ = 0; // those whose press set_pointer_claim()'s took
    PointerClaim pointer_claim_;
    PointerState mouse_;
    PointerPosition mouse_position_;
    std::vector<Touch> touches_;
    std::vector<Pad> pads_;
    SDL_JoystickID active_pad_ = 0; // 0 for none
    InputDevice device_ = InputDevice::KeyboardMouse;
    bool capturing_ = false;
    CaptureDevice capture_device_ = CaptureDevice::Any;
    float width_pixels_ = 0.0f;
    float height_pixels_ = 0.0f;
    float pixel_density_ = 1.0f;
};

} // namespace cogs::input
