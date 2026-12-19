#include "cogs/input/input.h"

#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_touch.h>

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

bool moved_past_drag_threshold(PointerPosition start, PointerPosition position) {
    float delta_x = position.x - start.x;
    float delta_y = position.y - start.y;
    return delta_x * delta_x + delta_y * delta_y > drag_threshold_pixels * drag_threshold_pixels;
}

// a touch or a pen also arrives as a mouse SDL synthesises from it
bool is_synthesised_mouse(SDL_MouseID which) {
    return which == SDL_TOUCH_MOUSEID || which == SDL_PEN_MOUSEID;
}

} // namespace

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
    bindings_.push_back({add(binding.action), binding.source, binding.code});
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
    pending_.pointer_events_.clear();
    pending_.events_.clear();
    reset_sources();
    touches_.clear();
}

void Input::set_pointer_space(float width_pixels, float height_pixels, float pixel_density) {
    width_pixels_ = width_pixels;
    height_pixels_ = height_pixels;
    pixel_density_ = pixel_density > 0.0f ? pixel_density : 1.0f;
}

void Input::reset_sources() {
    keys_.fill(false);
    mouse_buttons_ = 0;
    mouse_ = PointerState{};
}

void Input::handle_event(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (event.key.repeat || event.key.scancode >= SDL_SCANCODE_COUNT) {
            return;
        }
        keys_[event.key.scancode] = event.key.down;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (is_synthesised_mouse(event.button.which)) {
            return;
        }
        std::uint32_t bit = mouse_button_bit(event.button.button);
        mouse_buttons_ = event.button.down ? mouse_buttons_ | bit : mouse_buttons_ & ~bit;
        if (event.button.button == SDL_BUTTON_LEFT) { // only the left button makes pointer events
            pointer_event(mouse_pointer_id, event.button.down ? PointerKind::Down : PointerKind::Up,
                          {event.button.x * pixel_density_, event.button.y * pixel_density_}, false,
                          mouse_);
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        if (is_synthesised_mouse(event.motion.which)) {
            return;
        }
        pointer_event(mouse_pointer_id, PointerKind::Move,
                      {event.motion.x * pixel_density_, event.motion.y * pixel_density_}, false,
                      mouse_);
        break;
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
            if (touch == nullptr) {
                touches_.push_back({finger.touchID, finger.fingerID, free_touch_id(), {}});
                touch = &touches_.back();
            }
            pointer_event(touch->id, PointerKind::Down, position, true, touch->state);
        } else if (touch == nullptr) {
            return; // a finger that went down before the map was set
        } else if (event.type == SDL_EVENT_FINGER_MOTION) {
            pointer_event(touch->id, PointerKind::Move, position, true, touch->state);
        } else {
            pointer_event(touch->id, PointerKind::Up, position, true, touch->state);
            *touch = touches_.back();
            touches_.pop_back();
        }
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST: // the key-up events go to another window
        keys_.fill(false);
        break;
    default:
        return;
    }
    update_actions();
}

void Input::pointer_event(std::uint32_t id, PointerKind kind, PointerPosition position,
                          bool is_touch, PointerState &state) {
    switch (kind) {
    case PointerKind::Down:
        state = {true, false, position};
        break;
    case PointerKind::Move:
        if (state.down && !state.dragging) {
            state.dragging = moved_past_drag_threshold(state.start, position);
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
    events.push_back({id, kind, position, is_touch});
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
        return (mouse_buttons_ & mouse_button_bit(binding.code)) != 0;
    case InputSource::Touch:
        return !touches_.empty();
    case InputSource::PointerDrag: {
        bool dragging = mouse_.dragging;
        for (const Touch &touch : touches_) {
            dragging = dragging || touch.state.dragging;
        }
        return dragging;
    }
    }
    return false;
}

// Runs after every event, so a press and release between two frames leaves both edges.
void Input::update_actions() {
    for (std::size_t action = 0; action < pending_.actions_.size(); ++action) {
        bool down = false;
        for (const ActionMap::Entry &binding : map_.bindings()) {
            down = down || (binding.action == action && source_down(binding));
        }
        ActionState &state = pending_.actions_[action];
        if (down != state.held) {
            pending_.events_.push_back({down ? InputEvent::Kind::ActionPressed
                                             : InputEvent::Kind::ActionReleased,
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
    pending_.clear_edges();
}

} // namespace cogs::input
