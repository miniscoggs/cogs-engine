#include "cogs/input/input.h"

#include "cogs/input/binding_names.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_touch.h>

#include <algorithm>
#include <utility>

namespace cogs::input {

namespace {

constexpr Binding default_bindings[] = {
    {"confirm", InputSource::Key, SDL_SCANCODE_SPACE},
    {"confirm", InputSource::Key, SDL_SCANCODE_RETURN},
    {"confirm", InputSource::Key, SDL_SCANCODE_KP_ENTER},
    {"confirm", InputSource::Touch, 0},
    {"cancel", InputSource::Key, SDL_SCANCODE_BACKSPACE},
    {"pointer_press", InputSource::MouseButton, SDL_BUTTON_LEFT},
    {"pointer_press", InputSource::Touch, 0},
    {"pointer_drag", InputSource::PointerDrag, 0},
    {"quit", InputSource::Key, SDL_SCANCODE_ESCAPE},
};

constexpr std::uint32_t mouse_button_bit(std::uint32_t button) {
    return button >= 1 && button <= 32 ? std::uint32_t{1} << (button - 1) : 0;
}

constexpr std::uint32_t bit_of(std::uint32_t index) {
    return index < 32 ? std::uint32_t{1} << index : 0;
}

// whether an axis pushed `amount` towards one direction counts as pushed
bool axis_pushed(bool was_pushed, float amount) {
    return amount >= (was_pushed ? axis_release_threshold : axis_press_threshold);
}

// a touch or a pen also arrives as a mouse SDL synthesises from it
bool is_synthesised_mouse(SDL_MouseID which) {
    return which == SDL_TOUCH_MOUSEID || which == SDL_PEN_MOUSEID;
}

} // namespace

bool past_drag_threshold(PointerPosition start, PointerPosition position) {
    float delta_x = position.x - start.x;
    float delta_y = position.y - start.y;
    return delta_x * delta_x + delta_y * delta_y > drag_threshold_pixels * drag_threshold_pixels;
}

ActionMap::ActionMap(std::span<const Binding> table) {
    for (const Binding &binding : table) {
        bind(binding);
    }
}

ActionId ActionMap::add(std::string_view name) {
    ActionId existing = find(name);
    if (existing != no_action) {
        return existing;
    }
    names_.emplace_back(name);
    return static_cast<ActionId>(names_.size() - 1);
}

void ActionMap::bind(const Binding &binding) {
    auto known = std::find(contexts_.begin(), contexts_.end(), binding.context);
    const auto context = static_cast<ContextId>(known - contexts_.begin());
    if (known == contexts_.end()) {
        contexts_.emplace_back(binding.context);
    }
    bindings_.push_back({add(binding.action), binding.source, binding.code, context});
}

ActionId ActionMap::find(std::string_view name) const {
    for (std::size_t index = 0; index < names_.size(); ++index) {
        if (names_[index] == name) {
            return static_cast<ActionId>(index);
        }
    }
    return no_action;
}

std::string_view ActionMap::name(ActionId action) const {
    return action < names_.size() ? std::string_view(names_[action]) : std::string_view();
}

std::string_view ActionMap::context_name(ContextId context) const {
    return context < contexts_.size() ? std::string_view(contexts_[context]) : std::string_view();
}

ActionMap default_action_map() { return ActionMap(default_bindings); }

ActionState InputFrame::action(ActionId action) const {
    return action < actions_.size() ? actions_[action] : ActionState{};
}

void InputFrame::clear_edges() {
    for (ActionState &state : actions_) {
        state.pressed = false;
        state.released = false;
    }
    pointer_events_.clear();
    events_.clear();
}

Input::Input(ActionMap map) { set_action_map(std::move(map)); }

void Input::set_action_map(ActionMap map) {
    map_ = std::move(map);
    pending_.actions_.assign(map_.action_count(), ActionState{});
    std::erase_if(pending_.events_, [](const InputEvent &event) { // their ids are the old map's
        return event.kind == InputEvent::Kind::ActionPressed ||
               event.kind == InputEvent::Kind::ActionReleased;
    });
    binding_states_.assign(map_.bindings().size(), BindingState{});
    update_bindings_active();
}

void Input::set_active_contexts(std::span<const std::string_view> names) {
    active_contexts_.assign(names.begin(), names.end());
    update_bindings_active();
}

void Input::update_bindings_active() {
    std::span<const ActionMap::Entry> bindings = map_.bindings();
    for (std::size_t index = 0; index < bindings.size(); ++index) {
        const ActionMap::Entry &binding = bindings[index];
        BindingState &state = binding_states_[index];
        const bool active = binding.context == always_context ||
                            std::find(active_contexts_.begin(), active_contexts_.end(),
                                      map_.context_name(binding.context)) != active_contexts_.end();
        if (active && !state.active) {
            state.blocked = source_down(binding);
        }
        state.active = active;
    }
    for (std::size_t action = 0; action < pending_.actions_.size(); ++action) {
        pending_.actions_[action].held = action_down(static_cast<ActionId>(action));
    }
}

void Input::begin_capture(CaptureDevice device) {
    capturing_ = true;
    capture_device_ = device;
}

std::string Input::label(const BindingSource &source) const {
    const Pad *pad = find_pad(active_pad_);
    if (pad == nullptr && !pads_.empty()) {
        pad = &pads_.front();
    }
    return binding_label(source, pad != nullptr ? pad->handle.get() : nullptr);
}

void Input::set_pointer_space(float width_pixels, float height_pixels, float pixel_density) {
    width_pixels_ = width_pixels;
    height_pixels_ = height_pixels;
    pixel_density_ = pixel_density > 0.0f ? pixel_density : 1.0f;
}

void Input::handle_event(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (event.key.repeat || event.key.scancode >= SDL_SCANCODE_COUNT) {
            return;
        }
        keys_[event.key.scancode] = event.key.down;
        if (event.key.down) {
            use_device(InputDevice::KeyboardMouse, false);
            capture_press({InputSource::Key, static_cast<std::uint32_t>(event.key.scancode)});
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (is_synthesised_mouse(event.button.which)) {
            return;
        }
        const PointerPosition position = {event.button.x * pixel_density_,
                                          event.button.y * pixel_density_};
        const std::uint32_t bit = mouse_button_bit(event.button.button);
        mouse_buttons_ = event.button.down ? mouse_buttons_ | bit : mouse_buttons_ & ~bit;
        claimed_mouse_buttons_ &= ~bit;
        if (event.button.down) {
            use_device(InputDevice::KeyboardMouse, true);
            claimed_mouse_buttons_ |= claims(position) ? bit : 0;
        }
        if (event.button.button == SDL_BUTTON_LEFT) { // only the left button makes pointer events
            pointer_event(mouse_pointer_id, event.button.down ? PointerKind::Down : PointerKind::Up,
                          position, false, mouse_);
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        if (is_synthesised_mouse(event.motion.which)) {
            return;
        }
        const PointerPosition position = {event.motion.x * pixel_density_,
                                          event.motion.y * pixel_density_};
        // the system also sends motion for a mouse at rest, eg as a window opens under it
        if (position.x != mouse_position_.x || position.y != mouse_position_.y) {
            mouse_position_ = position;
            use_device(InputDevice::KeyboardMouse, true);
        }
        pointer_event(mouse_pointer_id, PointerKind::Move, position, false, mouse_);
        break;
    }
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
        const SDL_TouchFingerEvent &finger = event.tfinger;
        if (finger.touchID == SDL_MOUSE_TOUCHID) {
            return;
        }
        PointerPosition position = {finger.x * width_pixels_, finger.y * height_pixels_};
        Touch *touch = find_touch(finger.touchID, finger.fingerID);
        if (event.type == SDL_EVENT_FINGER_DOWN) {
            use_device(InputDevice::Touch, true);
            if (touch == nullptr) {
                touches_.push_back({finger.touchID, finger.fingerID, free_touch_id(), {}});
                touch = &touches_.back();
            }
            touch->claimed = claims(position);
            pointer_event(touch->id, PointerKind::Down, position, true, touch->state);
        } else if (touch == nullptr) {
            return; // a finger whose press never came here, eg the debug overlay took it
        } else if (event.type == SDL_EVENT_FINGER_MOTION) {
            pointer_event(touch->id, PointerKind::Move, position, true, touch->state);
        } else {
            pointer_event(touch->id, PointerKind::Up, position, true, touch->state,
                          event.type == SDL_EVENT_FINGER_CANCELED);
            *touch = touches_.back();
            touches_.pop_back();
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_ADDED: {
        SDL_Gamepad *gamepad = SDL_OpenGamepad(event.gdevice.which);
        if (gamepad == nullptr) {
            SDL_Log("cogs: cannot open a controller: %s", SDL_GetError());
            return;
        }
        add_pad(event.gdevice.which, gamepad);
        break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED:
        remove_pad(event.gdevice.which);
        return;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        pad_button(event.gbutton.which, event.gbutton.button, event.gbutton.down);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        pad_axis(event.gaxis.which, event.gaxis.axis,
                 static_cast<float>(event.gaxis.value) / SDL_JOYSTICK_AXIS_MAX);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: // the key-up events go to another window
        keys_.fill(false);
        break;
    default:
        return;
    }
    update_actions();
}

bool Input::claims(PointerPosition position) const {
    return pointer_claim_ && pointer_claim_(position);
}

// `pointer` is whether the mouse or a finger did it, rather than a key or a controller.
void Input::use_device(InputDevice device, bool pointer) {
    pending_.pointer_used_last_ = pointer;
    if (device == device_) {
        return;
    }
    device_ = device;
    InputEvent event;
    event.kind = InputEvent::Kind::DeviceChanged;
    event.device = device;
    pending_.events_.push_back(event);
}

void Input::capture_press(const BindingSource &source) {
    const CaptureDevice from =
        source.source == InputSource::Key ? CaptureDevice::Keyboard : CaptureDevice::Controller;
    if (!capturing_ || (capture_device_ != CaptureDevice::Any && capture_device_ != from)) {
        return;
    }
    capturing_ = false;
    InputEvent event;
    event.kind = InputEvent::Kind::Captured;
    event.captured = source;
    pending_.events_.push_back(event);
    std::span<const ActionMap::Entry> bindings = map_.bindings();
    for (std::size_t index = 0; index < bindings.size(); ++index) {
        if (BindingSource{bindings[index].source, bindings[index].code} == source) {
            binding_states_[index].blocked = true;
        }
    }
}

const Input::Pad *Input::find_pad(SDL_JoystickID id) const {
    auto found =
        std::find_if(pads_.begin(), pads_.end(), [id](const Pad &pad) { return pad.id == id; });
    return found != pads_.end() ? &*found : nullptr;
}

Input::Pad *Input::find_pad(SDL_JoystickID id) {
    return const_cast<Pad *>(std::as_const(*this).find_pad(id));
}

Input::Pad &Input::add_pad(SDL_JoystickID id, SDL_Gamepad *handle) {
    Pad *known = find_pad(id);
    if (known != nullptr) {
        known->handle.reset(handle); // SDL counts opens, so this drops the extra one
        return *known;
    }
    Pad &pad = pads_.emplace_back();
    pad.id = id;
    pad.handle.reset(handle);
    InputEvent event;
    event.kind = InputEvent::Kind::GamepadConnected;
    pending_.events_.push_back(event);
    return pad;
}

void Input::remove_pad(SDL_JoystickID id) {
    std::erase_if(pads_, [id](const Pad &pad) { return pad.id == id; });
    if (id != active_pad_ || active_pad_ == 0) {
        return;
    }
    active_pad_ = 0;
    update_actions(); // the releases come before the event
    InputEvent event;
    event.kind = InputEvent::Kind::GamepadDisconnected;
    pending_.events_.push_back(event);
}

// A pad SDL never announced is a simulated one, which connects with its first press.
void Input::pad_button(SDL_JoystickID id, std::uint32_t button, bool down) {
    Pad *pad = find_pad(id);
    if (!down) {
        if (pad != nullptr) {
            pad->buttons &= ~bit_of(button);
        }
        return;
    }
    if (pad == nullptr) {
        pad = &add_pad(id, nullptr);
    }
    pad->buttons |= bit_of(button);
    active_pad_ = id;
    use_device(InputDevice::Controller, false);
    capture_press({InputSource::GamepadButton, button});
}

void Input::pad_axis(SDL_JoystickID id, std::uint32_t axis, float value) {
    const std::uint32_t bit = bit_of(axis);
    Pad *pad = find_pad(id);
    const bool was_positive = pad != nullptr && (pad->pushed_positive & bit) != 0;
    const bool was_negative = pad != nullptr && (pad->pushed_negative & bit) != 0;
    const bool positive = axis_pushed(was_positive, value);
    const bool negative = axis_pushed(was_negative, -value);
    if (positive == was_positive && negative == was_negative) {
        return; // a drifting stick is not input
    }
    if (pad == nullptr) {
        pad = &add_pad(id, nullptr);
    }
    pad->pushed_positive = positive ? pad->pushed_positive | bit : pad->pushed_positive & ~bit;
    pad->pushed_negative = negative ? pad->pushed_negative | bit : pad->pushed_negative & ~bit;
    if ((positive && !was_positive) || (negative && !was_negative)) {
        active_pad_ = id;
        use_device(InputDevice::Controller, false);
        capture_press(
            {positive ? InputSource::GamepadAxisPositive : InputSource::GamepadAxisNegative, axis});
    }
}

void Input::pointer_event(std::uint32_t id, PointerKind kind, PointerPosition position,
                          bool is_touch, PointerState &state, bool cancelled) {
    switch (kind) {
    case PointerKind::Down:
        state = {true, false, position};
        break;
    case PointerKind::Move:
        if (state.down && !state.dragging) {
            state.dragging = past_drag_threshold(state.start, position);
        }
        break;
    case PointerKind::Up:
        state.down = false;
        state.dragging = false;
        break;
    }

    std::vector<PointerEvent> &events = pending_.pointer_events_;
    if (kind == PointerKind::Move) {
        for (std::size_t index = events.size(); index-- > 0;) {
            if (events[index].id == id && events[index].is_touch == is_touch) {
                if (events[index].kind == PointerKind::Move) {
                    events[index].position = position;
                    return;
                }
                break;
            }
        }
    }
    pending_.events_.push_back(
        {InputEvent::Kind::Pointer, no_action, static_cast<std::uint32_t>(events.size())});
    events.push_back({id, kind, position, is_touch, cancelled});
}

Input::Touch *Input::find_touch(SDL_TouchID touch, SDL_FingerID finger) {
    for (Touch &candidate : touches_) {
        if (candidate.touch == touch && candidate.finger == finger) {
            return &candidate;
        }
    }
    return nullptr;
}

std::uint32_t Input::free_touch_id() const {
    for (std::uint32_t id = mouse_pointer_id + 1;; ++id) {
        bool taken = false;
        for (const Touch &touch : touches_) {
            taken = taken || touch.id == id;
        }
        if (!taken) {
            return id;
        }
    }
}

bool Input::source_down(const ActionMap::Entry &binding) const {
    switch (binding.source) {
    case InputSource::Key:
        return binding.code < SDL_SCANCODE_COUNT && keys_[binding.code];
    case InputSource::MouseButton:
        return (mouse_buttons_ & ~claimed_mouse_buttons_ & mouse_button_bit(binding.code)) != 0;
    case InputSource::Touch:
        return std::any_of(touches_.begin(), touches_.end(),
                           [](const Touch &touch) { return !touch.claimed; });
    case InputSource::PointerDrag:
        return (mouse_.dragging &&
                (claimed_mouse_buttons_ & mouse_button_bit(SDL_BUTTON_LEFT)) == 0) ||
               std::any_of(touches_.begin(), touches_.end(), [](const Touch &touch) {
                   return touch.state.dragging && !touch.claimed;
               });
    case InputSource::GamepadButton:
    case InputSource::GamepadAxisPositive:
    case InputSource::GamepadAxisNegative: {
        const Pad *pad = find_pad(active_pad_);
        if (pad == nullptr) {
            return false;
        }
        const std::uint32_t down = binding.source == InputSource::GamepadButton ? pad->buttons
                                   : binding.source == InputSource::GamepadAxisPositive
                                       ? pad->pushed_positive
                                       : pad->pushed_negative;
        return (down & bit_of(binding.code)) != 0;
    }
    }
    return false;
}

bool Input::action_down(ActionId action) const {
    std::span<const ActionMap::Entry> bindings = map_.bindings();
    for (std::size_t index = 0; index < bindings.size(); ++index) {
        const BindingState &state = binding_states_[index];
        if (bindings[index].action == action && state.active && !state.blocked &&
            source_down(bindings[index])) {
            return true;
        }
    }
    return false;
}

// Runs after every event, so a press and release between two frames leaves both edges.
void Input::update_actions() {
    for (std::size_t index = 0; index < binding_states_.size(); ++index) {
        BindingState &state = binding_states_[index];
        state.blocked = state.blocked && source_down(map_.bindings()[index]);
    }
    for (std::size_t action = 0; action < pending_.actions_.size(); ++action) {
        const bool down = action_down(static_cast<ActionId>(action));
        ActionState &state = pending_.actions_[action];
        if (down != state.held) {
            pending_.events_.push_back(
                {down ? InputEvent::Kind::ActionPressed : InputEvent::Kind::ActionReleased,
                 static_cast<ActionId>(action), 0});
        }
        state.pressed = state.pressed || (down && !state.held);
        state.released = state.released || (!down && state.held);
        state.held = down;
    }
}

void Input::end_frame(InputFrame &frame) {
    frame.actions_ = pending_.actions_;
    frame.pointer_events_ = pending_.pointer_events_;
    frame.events_ = pending_.events_;
    frame.pointer_used_last_ = pending_.pointer_used_last_;
    pending_.clear_edges();
}

} // namespace cogs::input
