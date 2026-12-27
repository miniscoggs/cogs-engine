#include "cogs/debug/debug_host.h"

#include "cogs/core/memory.h"
#include "console_window.h"
#include "host_commands.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_touch.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_wgpu.h>
#include <imgui_internal.h> // for hit-testing a point
#include <implot.h>
#include <webgpu/webgpu.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/em_js.h>

// clang-format off
EM_JS_DEPS(cogs_debug_download, "$FS,$UTF8ToString");
EM_JS(void, cogs_debug_download, (const char *path), {
    if (typeof document === "undefined") { // under Node
        return;
    }
    var file = UTF8ToString(path);
    var url = URL.createObjectURL(new Blob([FS.readFile(file)], { type: "application/json" }));
    var link = document.createElement("a");
    link.href = url;
    link.download = file.substring(file.lastIndexOf("/") + 1);
    link.click();
    setTimeout(function () { URL.revokeObjectURL(url); }, 10000); // once the browser has read it
});
// clang-format on
#endif

#include <algorithm>
#include <bitset>
#include <cinttypes>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>

namespace cogs::debug {

namespace {

constexpr float panel_margin = 10.0f;
constexpr float error_panel_width = 720.0f; // narrower in a window too small for it
constexpr float error_panel_height = 360.0f;
constexpr float window_cascade = 30.0f; // between windows that do not place themselves
constexpr float window_least_length = 100.0f;
constexpr float stat_gap = 16.0f;
constexpr double fallback_delta_seconds = 1.0 / 60.0;

// ImGui's free gets no size, which Allocator::deallocate needs, so each block starts with it;
// the header keeps the malloc-like alignment ImGui expects
constexpr std::size_t allocation_header_bytes = alignof(std::max_align_t);

void *imgui_allocate(std::size_t size, void *allocator) {
    void *block = static_cast<Allocator *>(allocator)->allocate(size + allocation_header_bytes,
                                                                allocation_header_bytes);
    if (block == nullptr) {
        return nullptr;
    }
    std::memcpy(block, &size, sizeof(size));
    return static_cast<std::byte *>(block) + allocation_header_bytes;
}

void imgui_free(void *ptr, void *allocator) {
    if (ptr == nullptr) {
        return;
    }
    std::byte *block = static_cast<std::byte *>(ptr) - allocation_header_bytes;
    std::size_t size = 0;
    std::memcpy(&size, block, sizeof(size));
    static_cast<Allocator *>(allocator)->deallocate(block, size + allocation_header_bytes,
                                                    allocation_header_bytes);
}

// The current ImGui window, in target pixels.
PanelRect current_window_rect() {
    const ImVec2 position = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    return {position.x * scale.x, position.y * scale.y, size.x * scale.x, size.y * scale.y};
}

// Has the browser save a copy of a file, as the page's own files are hard to reach.
void offer_download([[maybe_unused]] const std::string &path) {
#ifdef __EMSCRIPTEN__
    cogs_debug_download(path.c_str());
#endif
}

// Whatever ImGui last saw may have changed while it ran no frames.
void forget_input() {
    ImGuiIO &io = ImGui::GetIO();
    io.ClearInputKeys();
    io.ClearInputMouse();
}

std::uint32_t button_bit(std::uint8_t button) {
    return button >= 1 && button <= 32 ? std::uint32_t{1} << (button - 1) : 0;
}

// Where a key is on the keyboard; F1 also by its name, for one put elsewhere.
SDL_Scancode key_position(const SDL_KeyboardEvent &key) {
    return key.key == SDLK_F1 ? SDL_SCANCODE_F1 : key.scancode;
}

// The keys that are the host's whatever is shown.
bool is_host_key(const SDL_KeyboardEvent &key) {
    return key_position(key) == SDL_SCANCODE_F1 || key.scancode == SDL_SCANCODE_GRAVE;
}

struct RegisteredStat {
    DebugStat stat;
    bool visible = false;
};

struct RegisteredWindow {
    DebugWindow window;
    std::string label; // the title, with the name as its ImGui id
    bool visible = false;
    PanelRect rect;
};

} // namespace

struct DebugHost::Impl {
    render::Renderer *renderer = nullptr;
    SDL_Window *window = nullptr;
    bool initialised = false;
    bool in_frame = false;
    std::optional<ErrorReport> error;
    std::string error_note; // on the panel once its report is saved
    Reporter reporter;
    bool resume_pressed = false;
    // held by pointer, as a window's draw may register another
    std::vector<std::unique_ptr<RegisteredWindow>> windows;
    std::vector<RegisteredStat> stats;
    std::vector<std::function<void(const StepResult &)>> frame_listeners;
    // mouse buttons (bit n-1 for button n) whose press began on a window or on the game, and
    // fingers and keys whose press the host took: each keeps its owner until released
    std::uint32_t claimed_buttons = 0;
    std::uint32_t game_buttons = 0;
    std::vector<SDL_FingerID> claimed_fingers;
    std::bitset<SDL_SCANCODE_COUNT> claimed_keys;
    ConsoleState console;
    ConsoleWindow console_view;
    bool grave_typing = false; // the last key to go down is the grave key, still held: text is its

    RegisteredWindow *find(std::string_view name) const {
        for (const auto &entry : windows) {
            if (entry->window.name == name) {
                return entry.get();
            }
        }
        return nullptr;
    }

    RegisteredStat *find_stat(std::string_view name) {
        const auto found = std::find_if(stats.begin(), stats.end(), [name](const auto &entry) {
            return entry.stat.name == name;
        });
        return found != stats.end() ? &*found : nullptr;
    }

    bool any_stat_visible() const {
        return std::any_of(stats.begin(), stats.end(),
                           [](const RegisteredStat &entry) { return entry.visible; });
    }

    // whether ImGui has anything up, and so runs frames and takes input
    bool active() const {
        const auto visible = [](const auto &entry) { return entry->visible; };
        return initialised &&
               (any_stat_visible() || std::any_of(windows.begin(), windows.end(), visible));
    }

    bool show(std::string_view name, bool visible) {
        RegisteredWindow *entry = find(name);
        if (entry == nullptr) {
            return false;
        }
        if (visible && initialised && !active()) {
            forget_input();
        }
        entry->visible = visible;
        if (!visible) {
            entry->rect = {};
            if (initialised) {
                release_keyboard(name == console_window);
            }
        }
        return true;
    }

    bool show_stat(std::string_view name, bool visible) {
        RegisteredStat *entry = find_stat(name);
        if (entry == nullptr) {
            return false;
        }
        if (visible && initialised && !active()) {
            forget_input();
        }
        entry->visible = visible;
        return true;
    }

    bool console_open() const { return find(console_window)->visible; }

    // After a window was hidden. ImGui would do each of these in its next frame, which may be
    // after more keys, or never when that was its last window.
    void release_keyboard(bool from_console) {
        if (from_console) {
            ImGui::ClearActiveID();
            ImGui::GetIO().WantCaptureKeyboard = false;
            ImGui::GetIO().WantTextInput = false;
        }
        if (!active() && window != nullptr && SDL_TextInputActive(window)) {
            SDL_StopTextInput(window);
        }
    }

    // The line a key is bound to; null while keys are for typing.
    const std::string *bound_line(const SDL_KeyboardEvent &key) const {
        const bool typing = console_open() || (active() && ImGui::GetIO().WantTextInput);
        return typing ? nullptr : console.bound(key_position(key));
    }

    // Whether ImGui would take the mouse at a point of the window. io.WantCaptureMouse answers only
    // for where the mouse was last frame.
    bool wants_pointer(float x, float y) const {
        if (!active()) {
            return false;
        }
        ImGuiWindow *hovered = nullptr;
        ImGui::FindHoveredWindowEx(ImVec2(x, y), true, &hovered, nullptr);
        return hovered != nullptr || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    }

    bool wants_keyboard() const {
        return active() && (console_open() || ImGui::GetIO().WantCaptureKeyboard ||
                            ImGui::GetIO().WantTextInput);
    }

    bool claims_button(const SDL_MouseButtonEvent &button) {
        const std::uint32_t bit = button_bit(button.button);
        if (!button.down) {
            const bool claimed = (claimed_buttons & bit) != 0;
            claimed_buttons &= ~bit;
            game_buttons &= ~bit;
            return claimed;
        }
        const bool claimed =
            game_buttons == 0 && (claimed_buttons != 0 || wants_pointer(button.x, button.y));
        (claimed ? claimed_buttons : game_buttons) |= bit;
        return claimed;
    }

    // Motion and the wheel go where the held buttons do, or by position with none held.
    bool claims_mouse_at(float x, float y) const {
        return claimed_buttons != 0 || (game_buttons == 0 && wants_pointer(x, y));
    }

    bool claims_finger(const SDL_TouchFingerEvent &finger, bool down, bool up) {
        if (down) {
            const ImVec2 size = active() ? ImGui::GetIO().DisplaySize : ImVec2();
            if (!wants_pointer(finger.x * size.x, finger.y * size.y)) {
                return false;
            }
            claimed_fingers.push_back(finger.fingerID);
            return true;
        }
        const auto found =
            std::find(claimed_fingers.begin(), claimed_fingers.end(), finger.fingerID);
        if (found == claimed_fingers.end()) {
            return false;
        }
        if (up) {
            claimed_fingers.erase(found);
        }
        return true;
    }

    // A key held since before ImGui wanted keys is still released to the game.
    bool claims_key(const SDL_KeyboardEvent &key) {
        if (is_host_key(key)) {
            return true;
        }
        if (key.scancode >= SDL_SCANCODE_COUNT) {
            return wants_keyboard();
        }
        if (key.down && !key.repeat) {
            claimed_keys[key.scancode] = wants_keyboard() || bound_line(key) != nullptr;
        }
        const bool claimed = claimed_keys[key.scancode];
        if (!key.down) {
            claimed_keys[key.scancode] = false;
        }
        return claimed || (key.repeat && wants_keyboard());
    }

    void draw_window(RegisteredWindow &entry, std::size_t index) {
        int flags = ImGuiWindowFlags_NoSavedSettings;
        const bool places_itself = static_cast<bool>(entry.window.prepare);
        if (places_itself) {
            flags |= entry.window.prepare();
        } else {
            const float offset = panel_margin + window_cascade * static_cast<float>(index);
            ImGui::SetNextWindowPos(ImVec2(offset, offset), ImGuiCond_FirstUseEver);
            const ImVec2 display = ImGui::GetIO().DisplaySize;
            const auto fit = [offset](float length, float available) {
                return std::max(std::min(length, available - offset - panel_margin),
                                window_least_length);
            };
            ImGui::SetNextWindowSize(ImVec2(fit(entry.window.width, display.x),
                                            fit(entry.window.height, display.y)),
                                     ImGuiCond_FirstUseEver);
        }
        bool open = true;
        if (ImGui::Begin(entry.label.c_str(), places_itself ? nullptr : &open, flags) &&
            entry.window.draw) {
            entry.window.draw();
        }
        entry.rect = current_window_rect();
        ImGui::End();
        if (!open || !entry.visible) { // closed, or hidden by its own draw
            show(entry.window.name, false);
        }
    }

    // where the panels start, below an open console
    float panel_top() const {
        return panel_margin + (console_open() ? ConsoleWindow::height() : 0.0f);
    }

    // The readouts that are on, along the bottom, where presses go through them to the game.
    void draw_stats() const {
        if (!any_stat_visible()) {
            return;
        }
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos(ImVec2(panel_margin, display.y - panel_margin), ImGuiCond_Always,
                                ImVec2(0.0f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        ImGui::Begin("##stats", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs);
        bool first = true;
        for (const RegisteredStat &entry : stats) {
            if (!entry.visible) {
                continue;
            }
            const std::string text = entry.stat.text();
            const float end =
                ImGui::GetItemRectMax().x + stat_gap + ImGui::CalcTextSize(text.c_str()).x;
            if (!first && end < display.x - 2.0f * panel_margin) {
                ImGui::SameLine(0.0f, stat_gap);
            }
            ImGui::TextUnformatted(text.c_str());
            first = false;
        }
        ImGui::End();
    }

    int prepare_error() const {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        const ImVec2 size(std::min(error_panel_width, display.x - 2.0f * panel_margin),
                          std::min(error_panel_height, display.y - panel_top() - panel_margin));
        ImGui::SetNextWindowPos(ImVec2(panel_margin, panel_top()), ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        return ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;
    }

    // The buttons come first, so they stay in place however long the text is.
    void draw_error(DebugHost &host) {
        if (!error) { // shown by name
            ImGui::TextUnformatted("No error.");
            return;
        }
        const bool resume = ImGui::Button("Resume");
        ImGui::SameLine();
        if (ImGui::Button("Copy")) {
            const std::string copied = error->what + "\n" + error->message + "\n" + error->traceback;
            ImGui::SetClipboardText(copied.c_str());
        }
        ImGui::SameLine();
        if (ImGui::Button("Save report")) {
            error_note = host.save_report("error panel", &*error);
            host.commands().print(error_note);
        }
        if (!error_note.empty()) {
            ImGui::TextWrapped("%s", error_note.c_str());
        }
        ImGui::Separator();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", error->what.c_str());
        ImGui::TextUnformatted(error->message.c_str());
        ImGui::Spacing();
        ImGui::TextUnformatted(error->traceback.c_str());
        ImGui::PopTextWrapPos();
        if (resume) {
            error.reset();
            resume_pressed = true;
            show(error_window, false);
        }
    }

};

DebugHost::DebugHost() : impl_(std::make_unique<Impl>()) {
    Impl *impl = impl_.get();
    register_window({std::string(error_window), "Error", Tier::Display,
                     [this, impl] { impl->draw_error(*this); },
                     [impl] { return impl->prepare_error(); }});
    register_window({std::string(console_window), "Console", Tier::Display,
                     [this, impl] { impl->console_view.draw(commands_, impl->console); },
                     ConsoleWindow::prepare});
    add_host_commands(*this);
}

DebugHost::~DebugHost() { shutdown(); }

bool DebugHost::init(SDL_Window *window, render::Renderer &renderer) {
    shutdown();
    if (!enabled_) {
        return true;
    }
    const render::Renderer::NativeDevice native = renderer.native_device();
    if (native.device == nullptr) {
        SDL_Log("cogs: debug: the overlay needs a ready renderer");
        return false;
    }
    // before the context, which is ImGui's first allocation
    ImGui::SetAllocatorFunctions(imgui_allocate, imgui_free, &memory::allocator(MemCategory::ui));
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // the panel's place is fixed, so there is nothing to save
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();

    if (window != nullptr && !ImGui_ImplSDL3_InitForOther(window)) {
        SDL_Log("cogs: debug: the ImGui SDL3 backend did not start");
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
        return false;
    }
    ImGui_ImplWGPU_InitInfo info;
    info.Device = static_cast<WGPUDevice>(native.device);
    info.RenderTargetFormat = static_cast<WGPUTextureFormat>(native.target_format);
    if (!ImGui_ImplWGPU_Init(&info)) {
        SDL_Log("cogs: debug: the ImGui WebGPU backend did not start");
        if (window != nullptr) {
            ImGui_ImplSDL3_Shutdown();
        }
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
        return false;
    }
    impl_->renderer = &renderer;
    impl_->window = window;
    impl_->initialised = true;
    SDL_Log("cogs-debug: host"); // marks a binary that has the host
    return true;
}

void DebugHost::shutdown() {
    Impl &impl = *impl_;
    if (!impl.initialised) {
        return;
    }
    if (impl.in_frame) {
        ImGui::EndFrame();
    }
    ImGui_ImplWGPU_Shutdown();
    if (impl.window != nullptr) {
        ImGui_ImplSDL3_Shutdown();
    }
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    Impl cleared; // a re-init keeps what is registered and shown, the error and the console
    cleared.windows = std::move(impl.windows);
    cleared.stats = std::move(impl.stats);
    cleared.frame_listeners = std::move(impl.frame_listeners);
    cleared.error = std::move(impl.error);
    cleared.error_note = std::move(impl.error_note);
    cleared.reporter = std::move(impl.reporter);
    cleared.console = std::move(impl.console);
    cleared.console_view = std::move(impl.console_view);
    impl = std::move(cleared);
    for (const auto &entry : impl.windows) {
        entry->rect = {};
    }
}

bool DebugHost::initialised() const { return impl_->initialised; }

bool DebugHost::register_window(DebugWindow window) {
    if (impl_->find(window.name) != nullptr) {
        SDL_Log("cogs-debug: there is already a window named '%s'", window.name.c_str());
        return false;
    }
    auto entry = std::make_unique<RegisteredWindow>();
    entry->label = window.title + "###" + window.name;
    entry->window = std::move(window);
    impl_->windows.push_back(std::move(entry));
    return true;
}

bool DebugHost::unregister_window(std::string_view name) {
    if (!impl_->show(name, false)) {
        return false;
    }
    std::erase_if(impl_->windows,
                  [name](const auto &entry) { return entry->window.name == name; });
    return true;
}

bool DebugHost::show_window(std::string_view name, bool visible) {
    return impl_->show(name, visible);
}

bool DebugHost::window_visible(std::string_view name) const {
    const RegisteredWindow *entry = impl_->find(name);
    return entry != nullptr && entry->visible;
}

PanelRect DebugHost::window_rect(std::string_view name) const {
    const RegisteredWindow *entry = impl_->find(name);
    return entry != nullptr ? entry->rect : PanelRect{};
}

std::vector<WindowInfo> DebugHost::windows() const {
    std::vector<WindowInfo> infos;
    infos.reserve(impl_->windows.size());
    for (const auto &entry : impl_->windows) {
        infos.push_back(
            {entry->window.name, entry->window.title, entry->window.tier, entry->visible});
    }
    return infos;
}

float DebugHost::panel_top() const { return impl_->panel_top(); }

bool DebugHost::register_stat(DebugStat stat) {
    if (impl_->find_stat(stat.name) != nullptr) {
        SDL_Log("cogs-debug: there is already a stat named '%s'", stat.name.c_str());
        return false;
    }
    impl_->stats.push_back({std::move(stat)});
    return true;
}

bool DebugHost::show_stat(std::string_view name, bool visible) {
    return impl_->show_stat(name, visible);
}

bool DebugHost::stat_visible(std::string_view name) const {
    const RegisteredStat *entry = impl_->find_stat(name);
    return entry != nullptr && entry->visible;
}

std::vector<std::string> DebugHost::stats() const {
    std::vector<std::string> names;
    names.reserve(impl_->stats.size());
    for (const RegisteredStat &entry : impl_->stats) {
        names.push_back(entry.stat.name);
    }
    return names;
}

void DebugHost::on_frame(std::function<void(const StepResult &)> listener) {
    impl_->frame_listeners.push_back(std::move(listener));
}

const render::Renderer *DebugHost::renderer() const { return impl_->renderer; }

bool DebugHost::run_command(std::string_view line) {
    if (enabled_) {
        commands_.run(line);
    } else if (!std::exchange(refusal_logged_, true)) {
        SDL_Log("cogs-debug: '%.*s' was not run: debug is off, start with --debug to turn it on",
                static_cast<int>(line.size()), line.data());
    }
    return true;
}

void DebugHost::use_storage(std::string_view folder) {
    if (enabled_) {
        impl_->console.use_storage(folder);
    }
}

ConsoleState &DebugHost::console() { return impl_->console; }

void DebugHost::set_reporter(Reporter reporter) { impl_->reporter = std::move(reporter); }

std::string DebugHost::save_report(std::string_view reason, const ErrorReport *error) {
    if (!impl_->reporter) {
        return "there is no game to report on";
    }
    const std::optional<SavedReport> saved = impl_->reporter(reason, error);
    if (!saved) {
        return "the report could not be saved; the log says why";
    }
    SDL_PathInfo info{};
    SDL_GetPathInfo(saved->path.c_str(), &info);
    SDL_Log("cogs-debug: report saved %s (%" PRIu64 " bytes)", saved->name.c_str(), info.size);
    offer_download(saved->path);
    return saved->path;
}

bool DebugHost::claims_input(const SDL_Event &event) {
    if (!enabled_) {
        return false;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        return impl_->claims_key(event.key);
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
        return impl_->grave_typing || impl_->wants_keyboard();
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        return impl_->claims_button(event.button);
    case SDL_EVENT_MOUSE_MOTION:
        return impl_->claims_mouse_at(event.motion.x, event.motion.y);
    case SDL_EVENT_MOUSE_WHEEL:
        return impl_->claims_mouse_at(event.wheel.mouse_x, event.wheel.mouse_y);
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
        return impl_->claims_finger(event.tfinger, event.type == SDL_EVENT_FINGER_DOWN, false);
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        return impl_->claims_finger(event.tfinger, false, true);
    default:
        return false;
    }
}

bool DebugHost::process_event(const SDL_Event &event) {
    if (!enabled_) {
        return false;
    }
    if (event.type == SDL_EVENT_KEY_DOWN) {
        impl_->grave_typing = event.key.scancode == SDL_SCANCODE_GRAVE;
        if (impl_->grave_typing) {
            if (!event.key.repeat) {
                impl_->show(console_window, !impl_->console_open());
            }
            return true;
        }
        const std::string *line = event.key.repeat ? nullptr : impl_->bound_line(event.key);
        if (line != nullptr) {
            run_command(std::string(*line)); // a copy, as the line may bind the key anew
            return true;
        }
    }
    if (event.type == SDL_EVENT_KEY_UP && event.key.scancode == SDL_SCANCODE_GRAVE) {
        impl_->grave_typing = false;
        return false;
    }
    if (event.type == SDL_EVENT_TEXT_INPUT && impl_->grave_typing) {
        return true;
    }
    // only while shown: with no window up no ImGui frames run, so its event queue would grow
    if (impl_->active() && impl_->window != nullptr) {
        ImGui_ImplSDL3_ProcessEvent(&event);
    }
    return false;
}

void DebugHost::show_error(ErrorReport report) {
    impl_->error = std::move(report);
    impl_->error_note.clear();
    impl_->resume_pressed = false;
    impl_->show(error_window, true);
}

void DebugHost::hide_error() {
    impl_->error.reset();
    impl_->show(error_window, false);
}

bool DebugHost::take_resume() { return std::exchange(impl_->resume_pressed, false); }

bool DebugHost::begin_frame(const StepResult &step) {
    if (!enabled_) {
        return false;
    }
    Impl &impl = *impl_;
    for (const auto &listener : impl.frame_listeners) {
        listener(step);
    }
    if (!impl.active()) {
        return false;
    }
    if (impl.in_frame) {
        ImGui::EndFrame(); // the last begin_frame() had no end_frame()
    }
    if (impl.window != nullptr) {
        ImGui_ImplSDL3_NewFrame();
    } else {
        ImGuiIO &io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(impl.renderer->width()),
                                static_cast<float>(impl.renderer->height()));
        io.DeltaTime =
            static_cast<float>(step.frame_ns > 0 ? step.frame_ns / 1e9 : fallback_delta_seconds);
    }
    ImGui_ImplWGPU_NewFrame();
    ImGui::NewFrame();
    impl.in_frame = true;
    return true;
}

void DebugHost::end_frame(render::RenderPass &pass) {
    Impl &impl = *impl_;
    if (!impl.in_frame) {
        return;
    }
    impl.in_frame = false;
    impl.draw_stats();
    for (std::size_t index = 0; index < impl.windows.size(); ++index) { // a draw may add to them
        RegisteredWindow &entry = *impl.windows[index];
        if (entry.visible) {
            impl.draw_window(entry, index);
        }
    }
    ImGui::Render();
    auto *encoder = static_cast<WGPURenderPassEncoder>(pass.native_encoder());
    if (encoder != nullptr) {
        ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), encoder);
    }
}

} // namespace cogs::debug
