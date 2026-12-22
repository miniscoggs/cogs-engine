#include "cogs/debug/debug_host.h"

#include "cogs/core/memory.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_log.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_wgpu.h>
#include <implot.h>
#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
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

} // namespace

struct DebugHost::Impl {
    render::Renderer *renderer = nullptr;
    SDL_Window *window = nullptr;
    bool initialised = false;
    bool visible = false;
    bool in_frame = false;
    StepResult step;
    std::uint64_t total_dropped_ns = 0;
    std::array<float, frame_history_length> frame_ms_history{}; // a ring, oldest at history_next
    std::size_t history_next = 0;
    std::size_t history_count = 0;
    PanelRect panel;
    std::optional<ErrorReport> error;
    bool resume_pressed = false;
    PanelRect error_panel;

    bool shows_anything() const { return visible || error.has_value(); }

    void record(const StepResult &frame_step) {
        step = frame_step;
        total_dropped_ns += frame_step.dropped_ns;
        frame_ms_history[history_next] = static_cast<float>(frame_step.frame_ns / ns_per_ms);
        history_next = (history_next + 1) % frame_history_length;
        history_count = std::min(history_count + 1, frame_history_length);
    }

    void draw_panel() {
        const float right = ImGui::GetIO().DisplaySize.x - panel_margin;
        ImGui::SetNextWindowPos(ImVec2(right, panel_margin), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
        if (ImGui::Begin("Cogs debug overlay", nullptr, flags)) {
            ImGui::TextUnformatted("Cogs debug (F1)");
            ImGui::TextUnformatted(renderer->adapter_name().c_str());
            ImGui::Separator();
            draw_timing();
            ImGui::Separator();
            draw_memory();
        }
        panel = current_window_rect();
        ImGui::End();
    }

    // The buttons come first, so they stay in place however long the text is.
    void draw_error_panel() {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        const ImVec2 size(std::min(error_panel_width, display.x - 2.0f * panel_margin),
                          std::min(error_panel_height, display.y - 2.0f * panel_margin));
        ImGui::SetNextWindowPos(ImVec2(panel_margin, panel_margin), ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoCollapse |
                                       ImGuiWindowFlags_NoSavedSettings;
        bool resume = false;
        if (ImGui::Begin("Error", nullptr, flags)) {
            resume = ImGui::Button("Resume");
            ImGui::SameLine();
            if (ImGui::Button("Copy")) {
                const std::string text = error->what + "\n" + error->message + "\n" + error->traceback;
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::Separator();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextDisabled("%s", error->what.c_str());
            ImGui::TextUnformatted(error->message.c_str());
            ImGui::Spacing();
            ImGui::TextUnformatted(error->traceback.c_str());
            ImGui::PopTextWrapPos();
        }
        error_panel = current_window_rect();
        ImGui::End();
        if (resume) {
            error.reset();
            error_panel = {};
            resume_pressed = true;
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

DebugHost::DebugHost() : impl_(std::make_unique<Impl>()) {}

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
    const bool visible = impl.visible;
    std::optional<ErrorReport> error = std::move(impl.error);
    impl = Impl{};
    impl.visible = visible; // a re-init keeps the toggle and the error
    impl.error = std::move(error);
}

bool DebugHost::initialised() const { return impl_->initialised; }

bool DebugHost::process_event(const SDL_Event &event) {
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F1 && !event.key.repeat) {
        set_visible(!impl_->visible);
        return true;
    }
    // only while shown: a hidden overlay runs no ImGui frames, so its event queue would grow
    if (impl_->initialised && impl_->shows_anything() && impl_->window != nullptr) {
        ImGui_ImplSDL3_ProcessEvent(&event);
    }
    return false;
}

void DebugHost::set_visible(bool visible) {
    if (visible && !impl_->shows_anything() && impl_->initialised) {
        forget_input();
    }
    impl_->visible = visible;
    if (!visible) {
        impl_->panel = {};
    }
}

bool DebugHost::visible() const { return impl_->visible; }

void DebugHost::show_error(ErrorReport report) {
    if (!impl_->shows_anything() && impl_->initialised) {
        forget_input();
    }
    impl_->error = std::move(report);
    impl_->resume_pressed = false;
}

void DebugHost::hide_error() {
    impl_->error.reset();
    impl_->error_panel = {};
}

bool DebugHost::take_resume() { return std::exchange(impl_->resume_pressed, false); }

bool DebugHost::begin_frame(const StepResult &step) {
    Impl &impl = *impl_;
    impl.record(step);
    if (!impl.initialised || !impl.shows_anything()) {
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
    if (impl.visible) {
        impl.draw_panel();
    }
    if (impl.error) {
        impl.draw_error_panel();
    }
    ImGui::Render();
    auto *encoder = static_cast<WGPURenderPassEncoder>(pass.native_encoder());
    if (encoder != nullptr) {
        ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), encoder);
    }
}

PanelRect DebugHost::panel_rect() const { return impl_->panel; }

PanelRect DebugHost::error_panel_rect() const { return impl_->error_panel; }

} // namespace cogs::debug
