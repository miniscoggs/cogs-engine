#include "cogs/debug/perf.h"

#include "cogs/core/memory.h"
#include "cogs/render/renderer.h"

#include <SDL3/SDL_log.h>
#include <imgui.h>
#include <implot.h>

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <utility>

namespace cogs::debug {

namespace {

constexpr std::size_t frame_history_length = 240; // four seconds at 60 frames per second
constexpr std::size_t fps_frames = 30;            // how many the fps stat averages, to be readable
constexpr float panel_margin = 10.0f;
constexpr float graph_width = 260.0f;
constexpr float graph_height = 70.0f;
constexpr double graph_floor_ms = 33.4; // the graph's y axis shows at least two 60 Hz frames
constexpr double bytes_per_kib = 1024.0;
constexpr double bytes_per_mib = 1024.0 * 1024.0;
constexpr double ns_per_ms = 1'000'000.0;
constexpr int call_groups_per_row = 2;

constexpr std::array<std::pair<PauseReason, const char *>, 3> pause_names = {{
    {PauseReason::Tactical, "tactical"},
    {PauseReason::Menu, "menu"},
    {PauseReason::Background, "background"},
}};

#if defined(__clang__) || defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
std::string
format(const char *pattern, ...) {
    std::array<char, 128> text{};
    va_list arguments;
    va_start(arguments, pattern);
    std::vsnprintf(text.data(), text.size(), pattern, arguments);
    va_end(arguments);
    return text.data();
}

// eg ", x0.5, paused: menu tools"; nothing for a clock running at its usual rate
std::string clock_state(const GameFigures &game) {
    const GameClock &clock = game.clock;
    std::string text = clock.time_scale() != 1.0 ? format(", x%g", clock.time_scale()) : "";
    if (clock.paused()) {
        text += ", paused:";
        for (const auto &[reason, name] : pause_names) {
            text += clock.paused_for(reason) ? std::string(" ") + name : "";
        }
        text += game.held_by_tools ? " tools" : "";
        text += game.held_by_error ? " error" : "";
    }
    return text;
}

std::uint32_t total_calls(const GameFigures &figures) {
    std::uint32_t total = 0;
    for (const auto &[group, calls] : figures.native_calls) {
        total += calls;
    }
    return total;
}

std::uint64_t tracked_bytes() {
    std::uint64_t total = 0;
    for (const CategoryStats &category : memory::stats().categories) {
        total += category.current_bytes;
    }
    return total;
}

class PerfDisplay {
  public:
    PerfDisplay(DebugHost &host, GameFigureSource game) : host_(host), game_(std::move(game)) {}

    void record(const StepResult &step) {
        step_ = step;
        app_ticks_ += step.ticks;
        total_dropped_ns_ += step.dropped_ns;
        frame_ms_history_[history_next_] = static_cast<float>(step.frame_ns / ns_per_ms);
        history_next_ = (history_next_ + 1) % frame_history_length;
        history_count_ = std::min(history_count_ + 1, frame_history_length);
        if (const std::optional<GameFigures> game = figures()) {
            const std::uint64_t ticks = game->clock.tick_count();
            game_ticks_this_frame_ = ticks > game_ticks_ ? ticks - game_ticks_ : 0;
            game_ticks_ = ticks;
        }
    }

    int prepare() const {
        const float right = ImGui::GetIO().DisplaySize.x - panel_margin;
        ImGui::SetNextWindowPos(ImVec2(right, host_.panel_top()), ImGuiCond_Always,
                                ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        return ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
               ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
               ImGuiWindowFlags_NoMove;
    }

    void draw() const {
        const std::optional<GameFigures> game = figures();
        ImGui::TextUnformatted("Cogs debug (F1)");
        ImGui::TextUnformatted(host_.renderer()->adapter_name().c_str());
        ImGui::Separator();
        draw_timing(game);
        ImGui::Separator();
        draw_memory(game);
        if (game) {
            ImGui::Separator();
            draw_calls(*game);
        }
    }

    std::string fps_text() const {
        const std::size_t count = std::min(history_count_, fps_frames);
        double total_ms = 0.0;
        for (std::size_t back = 1; back <= count; ++back) {
            total_ms += frame_ms_history_[(history_next_ + frame_history_length - back) %
                                          frame_history_length];
        }
        return format("%.0f fps", total_ms > 0.0 ? 1000.0 * static_cast<double>(count) / total_ms
                                                 : 0.0);
    }

    std::string frame_text() const { return format("frame %.2f ms", step_.frame_ns / ns_per_ms); }

    std::string draws_text() const {
        const render::FrameStats &stats = host_.renderer()->frame_stats();
        return format("%u draws, %u sprites", stats.draw_calls, stats.sprites);
    }

    std::string memory_text() const {
        std::string text = format("memory %.1f MiB", tracked_bytes() / bytes_per_mib);
        if (const std::optional<GameFigures> game = figures()) {
            text += format(", Lua %.1f", static_cast<double>(game->script_bytes) / bytes_per_mib);
        }
        return text;
    }

    std::string ticks_text() const {
        const std::optional<GameFigures> game = figures();
        if (!game) {
            return format("tick %" PRIu64, app_ticks_);
        }
        return (game->real_time ? format("tick %" PRIu64, game->clock.tick_count())
                                : std::string("turn-based")) +
               clock_state(*game);
    }

    std::string calls_text() const {
        const std::optional<GameFigures> game = figures();
        return format("%u calls", game ? total_calls(*game) : 0u);
    }

  private:
    std::optional<GameFigures> figures() const { return game_ ? game_() : std::nullopt; }

    void draw_timing(const std::optional<GameFigures> &game) const {
        const double frame_ms = step_.frame_ns / ns_per_ms;
        ImGui::Text("frame %.2f ms (%.0f fps)", frame_ms, frame_ms > 0.0 ? 1000.0 / frame_ms : 0.0);
        if (ImPlot::BeginPlot("##frame times", ImVec2(graph_width, graph_height),
                              ImPlotFlags_CanvasOnly | ImPlotFlags_NoInputs)) {
            const float slowest =
                *std::max_element(frame_ms_history_.begin(), frame_ms_history_.end());
            ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, 0);
            ImPlot::SetupAxesLimits(0, frame_history_length, 0,
                                    std::max(graph_floor_ms, static_cast<double>(slowest)),
                                    ImPlotCond_Always);
            ImPlotSpec spec;
            spec.Offset =
                history_count_ < frame_history_length ? 0 : static_cast<int>(history_next_);
            ImPlot::PlotLine("ms", frame_ms_history_.data(), static_cast<int>(history_count_), 1.0,
                             0.0, spec);
            ImPlot::EndPlot();
        }
        if (game) { // its own clock's, not the app stepper's
            ImGui::TextUnformatted(ticks_text().c_str());
            if (game->real_time) {
                ImGui::Text("%" PRIu64 " this frame, %u a second", game_ticks_this_frame_,
                            game->clock.ticks_per_second());
            }
        } else {
            ImGui::Text("ticks this frame %u, dropped %.2f ms (%.1f ms in all)", step_.ticks,
                        step_.dropped_ns / ns_per_ms, total_dropped_ns_ / ns_per_ms);
        }
        // the scene's, not ImGui's
        const render::FrameStats &stats = host_.renderer()->frame_stats();
        ImGui::Text("last frame %u draw calls, %u sprites", stats.draw_calls, stats.sprites);
    }

    static void draw_memory(const std::optional<GameFigures> &game) {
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
        if (game) { // what Lua says it uses, part of `scripts`
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("Lua");
            ImGui::TableNextColumn();
            ImGui::Text("%.1f", static_cast<double>(game->script_bytes) / bytes_per_kib);
        }
        ImGui::EndTable();
    }

    static void draw_calls(const GameFigures &game) {
        ImGui::Text("%u calls from script this frame", total_calls(game));
        const ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_RowBg;
        if (!ImGui::BeginTable("calls", 2 * call_groups_per_row, flags)) {
            return;
        }
        for (const auto &[group, calls] : game.native_calls) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(group.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%u", calls);
        }
        ImGui::EndTable();
    }

    DebugHost &host_;
    GameFigureSource game_;
    StepResult step_;
    std::uint64_t app_ticks_ = 0;
    std::uint64_t total_dropped_ns_ = 0;
    std::uint64_t game_ticks_ = 0; // the game clock's count at the last frame
    std::uint64_t game_ticks_this_frame_ = 0;
    std::array<float, frame_history_length> frame_ms_history_{}; // a ring, oldest at history_next_
    std::size_t history_next_ = 0;
    std::size_t history_count_ = 0;
};

} // namespace

void register_perf(DebugHost &host, GameFigureSource game) {
    SDL_Log("cogs-debug: perf");
    const bool has_game = static_cast<bool>(game);
    const auto display = std::make_shared<PerfDisplay>(host, std::move(game));
    host.on_frame([display](const StepResult &step) { display->record(step); });
    host.register_window({std::string(perf_window), "Performance", Tier::Display,
                          [display] { display->draw(); }, [display] { return display->prepare(); }});
    host.register_stat({"fps", [display] { return display->fps_text(); }});
    host.register_stat({"frame", [display] { return display->frame_text(); }});
    host.register_stat({"draws", [display] { return display->draws_text(); }});
    host.register_stat({"memory", [display] { return display->memory_text(); }});
    host.register_stat({"ticks", [display] { return display->ticks_text(); }});
    if (has_game) {
        host.register_stat({"calls", [display] { return display->calls_text(); }});
    }
}

} // namespace cogs::debug
