#include "cogs/debug/debug_host.h"

#include "cogs/core/memory.h"
#include "console_window.h"
#include "host_commands.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_touch.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_wgpu.h>
#include <imgui_internal.h> // for hit-testing a point
#include <implot.h>
#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>

namespace cogs::debug {

namespace {

constexpr std::size_t frame_history_length = 240; // four seconds at 60 frames per second
constexpr float panel_margin = 10.0f;
constexpr float error_panel_width = 720.0f; // narrower in a window too small for it
constexpr float error_panel_height = 360.0f;
constexpr float window_width = 420.0f; // where a window that does not place itself first opens
constexpr float window_height = 300.0f;
constexpr float window_cascade = 30.0f;
constexpr float graph_width = 260.0f;
constexpr float graph_height = 70.0f;
constexpr double graph_floor_ms = 33.4; // the graph's y axis shows at least two 60 Hz frames
constexpr double fallback_delta_seconds = 1.0 / 60.0;
constexpr double bytes_per_kib = 1024.0;
constexpr double ns_per_ms = 1'000'000.0;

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
    StepResult step;
    std::uint64_t total_dropped_ns = 0;
    std::array<float, frame_history_length> frame_ms_history{}; // a ring, oldest at history_next
    std::size_t history_next = 0;
    std::size_t history_count = 0;
    std::optional<ErrorReport> error;
    bool resume_pressed = false;
    // held by pointer, as a window's draw may register another
    std::vector<std::unique_ptr<RegisteredWindow>> windows;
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

    // whether ImGui has windows up, and so runs frames and takes input
    bool active() const {
        return initialised && std::any_of(windows.begin(), windows.end(),
                                          [](const auto &entry) { return entry->visible; });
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
            ImGui::SetNextWindowSize(ImVec2(window_width, window_height), ImGuiCond_FirstUseEver);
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

    void record(const StepResult &frame_step) {
        step = frame_step;
        total_dropped_ns += frame_step.dropped_ns;
        frame_ms_history[history_next] = static_cast<float>(frame_step.frame_ns / ns_per_ms);
        history_next = (history_next + 1) % frame_history_length;
        history_count = std::min(history_count + 1, frame_history_length);
    }

    // where the panels start, below an open console
    float panel_top() const {
        return panel_margin + (console_open() ? ConsoleWindow::height() : 0.0f);
    }

    int prepare_stats() const {
        const float right = ImGui::GetIO().DisplaySize.x - panel_margin;
        ImGui::SetNextWindowPos(ImVec2(right, panel_top()), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        return ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
               ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
               ImGuiWindowFlags_NoMove;
    }

    void draw_stats() {
        ImGui::TextUnformatted("Cogs debug (F1)");
        ImGui::TextUnformatted(renderer->adapter_name().c_str());
        ImGui::Separator();
        draw_timing();
        ImGui::Separator();
        draw_memory();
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
    void draw_error() {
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

    void draw_timing() {
        const double frame_ms = step.frame_ns / ns_per_ms;
        ImGui::Text("frame %.2f ms (%.0f fps)", frame_ms, frame_ms > 0.0 ? 1000.0 / frame_ms : 0.0);
        if (ImPlot::BeginPlot("##frame times", ImVec2(graph_width, graph_height),
                              ImPlotFlags_CanvasOnly | ImPlotFlags_NoInputs)) {
            const float slowest =
                *std::max_element(frame_ms_history.begin(), frame_ms_history.end());
            ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, 0);
            ImPlot::SetupAxesLimits(0, frame_history_length, 0,
                                    std::max(graph_floor_ms, static_cast<double>(slowest)),
                                    ImPlotCond_Always);
            ImPlotSpec spec;
            spec.Offset = history_count < frame_history_length ? 0 : static_cast<int>(history_next);
            ImPlot::PlotLine("ms", frame_ms_history.data(), static_cast<int>(history_count), 1.0,
                             0.0, spec);
            ImPlot::EndPlot();
        }
        ImGui::Text("ticks this frame %u, dropped %.2f ms (%.1f ms in all)", step.ticks,
                    step.dropped_ns / ns_per_ms, total_dropped_ns / ns_per_ms);
        const render::FrameStats &stats = renderer->frame_stats(); // the scene's, not ImGui's
        ImGui::Text("last frame %u draw calls, %u sprites", stats.draw_calls, stats.sprites);
    }

    static void draw_memory() {
        const ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg;
        if (!ImGui::BeginTable("memory", 3, flags)) {
            return;
        }
        ImGui::TableSetupColumn("memory");
        ImGui::TableSetupColumn("now KiB");
        ImGui::TableSetupColumn("peak KiB");
        ImGui::TableHeadersRow();
        const MemoryStats stats = memory::stats();
        for (std::size_t index = 0; index < mem_category_count; ++index) {
            const CategoryStats &category = stats.categories[index];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(mem_category_name(static_cast<MemCategory>(index)));
            ImGui::TableNextColumn();
            ImGui::Text("%.1f", category.current_bytes / bytes_per_kib);
            ImGui::TableNextColumn();
            ImGui::Text("%.1f", category.peak_bytes / bytes_per_kib);
        }
        ImGui::EndTable();
    }
};

DebugHost::DebugHost() : impl_(std::make_unique<Impl>()) {
    Impl *impl = impl_.get();
    register_window({std::string(stats_window), "Performance", Tier::Display,
                     [impl] { impl->draw_stats(); }, [impl] { return impl->prepare_stats(); }});
    register_window({std::string(error_window), "Error", Tier::Display,
                     [impl] { impl->draw_error(); }, [impl] { return impl->prepare_error(); }});
    register_window({std::string(console_window), "Console", Tier::Display,
                     [this, impl] { impl->console_view.draw(commands_, impl->console); },
                     ConsoleWindow::prepare});
    add_host_commands(*this);
}

DebugHost::~DebugHost() { shutdown(); }

bool DebugHost::init(SDL_Window *window, render::Renderer &renderer) {
    shutdown();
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
    Impl cleared; // a re-init keeps the windows, which are shown, the error and the console
    cleared.windows = std::move(impl.windows);
    cleared.error = std::move(impl.error);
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

bool DebugHost::run_command(std::string_view line) {
    commands_.run(line);
    return true;
}

void DebugHost::use_storage(std::string_view folder) { impl_->console.use_storage(folder); }

ConsoleState &DebugHost::console() { return impl_->console; }

bool DebugHost::claims_input(const SDL_Event &event) {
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

void DebugHost::set_visible(bool visible) { impl_->show(stats_window, visible); }

bool DebugHost::visible() const { return window_visible(stats_window); }

void DebugHost::show_error(ErrorReport report) {
    impl_->error = std::move(report);
    impl_->resume_pressed = false;
    impl_->show(error_window, true);
}

void DebugHost::hide_error() {
    impl_->error.reset();
    impl_->show(error_window, false);
}

bool DebugHost::take_resume() { return std::exchange(impl_->resume_pressed, false); }

bool DebugHost::begin_frame(const StepResult &step) {
    Impl &impl = *impl_;
    impl.record(step);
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
