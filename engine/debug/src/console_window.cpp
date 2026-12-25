#include "console_window.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>

namespace cogs::debug {

namespace {

constexpr float screen_share = 0.4f;
constexpr float background_alpha = 0.92f;
constexpr ImVec4 typed_color(0.55f, 0.8f, 1.0f, 1.0f); // a line that was run, a chosen candidate

struct InputLine {
    const CommandRegistry &commands;
    ConsoleState &state;
    LineCompleter &completer;
};

void replace_line(ImGuiInputTextCallbackData &data, const std::string &line, std::size_t cursor) {
    data.DeleteChars(0, data.BufTextLen);
    data.InsertChars(0, line.c_str());
    data.CursorPos = static_cast<int>(cursor);
    data.ClearSelection();
}

// Tab, Up and Down in the input line.
int edit_line(ImGuiInputTextCallbackData *data) {
    InputLine &input = *static_cast<InputLine *>(data->UserData);
    const std::string_view line(data->Buf, static_cast<std::size_t>(data->BufTextLen));
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        const std::optional<LineCompleter::Result> completed = input.completer.next(
            input.commands, line, static_cast<std::size_t>(data->CursorPos));
        if (completed) {
            replace_line(*data, completed->line, completed->cursor);
        }
        return 0;
    }
    const std::optional<std::string> recalled =
        data->EventKey == ImGuiKey_UpArrow ? input.state.older(line) : input.state.newer();
    if (recalled) {
        replace_line(*data, *recalled, recalled->size());
    }
    return 0;
}

void draw_scrollback(const CommandRegistry &commands, float height_below) {
    if (ImGui::BeginChild("scrollback", ImVec2(0.0f, -height_below), ImGuiChildFlags_None,
                          ImGuiWindowFlags_HorizontalScrollbar)) {
        const auto &lines = commands.scrollback();
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(lines.size()));
        while (clipper.Step()) {
            for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index) {
                const std::string &line = lines[static_cast<std::size_t>(index)];
                const bool was_run = line.compare(0, 2, "> ") == 0;
                if (was_run) {
                    ImGui::PushStyleColor(ImGuiCol_Text, typed_color);
                }
                ImGui::TextUnformatted(line.c_str());
                if (was_run) {
                    ImGui::PopStyleColor();
                }
            }
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) { // not scrolled up
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
}

} // namespace

float ConsoleWindow::height() { return std::floor(ImGui::GetIO().DisplaySize.y * screen_share); }

int ConsoleWindow::prepare() {
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x, height()), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(background_alpha);
    return ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove;
}

void ConsoleWindow::draw(CommandRegistry &commands, ConsoleState &state) {
    const ImGuiStyle &style = ImGui::GetStyle();
    draw_scrollback(commands, ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() +
                                  2.0f * style.ItemSpacing.y);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(">");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    InputLine input{commands, state, completer_};
    bool &stays_active = ImGui::GetIO().ConfigInputTextEnterKeepActive;
    const bool other_fields_stay = std::exchange(stays_active, true);
    const bool entered = ImGui::InputText(
        "##line", &line_,
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_EscapeClearsAll |
            ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackHistory,
        edit_line, &input);
    stays_active = other_fields_stay;
    // the line has the keyboard whenever nothing else in the window is in use, so from opening on
    if (!entered && !ImGui::IsAnyItemActive() &&
        ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        ImGui::SetKeyboardFocusHere(-1);
    }
    completer_.line_is(line_);
    draw_candidates();
    if (entered) {
        const std::string line = std::exchange(line_, {});
        state.remember(line);
        commands.run(line);
    }
}

// The one row of candidates that has the chosen one in it.
void ConsoleWindow::draw_candidates() const {
    const std::vector<std::string> &candidates = completer_.candidates();
    if (candidates.empty()) {
        ImGui::TextDisabled("Tab completes, Up and Down recall, ` closes");
        return;
    }
    const std::string count = std::to_string(completer_.selected() + 1) + " of " +
                              std::to_string(candidates.size());
    ImGui::TextDisabled("%s", count.c_str());
    const float gap = 2.0f * ImGui::GetStyle().ItemSpacing.x;
    const float room =
        ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(count.c_str()).x - gap;
    std::size_t first = 0;
    std::size_t end = 0;
    for (float used = 0.0f; end < candidates.size(); ++end) {
        const float width = ImGui::CalcTextSize(candidates[end].c_str()).x + gap;
        if (used + width > room && end > first) {
            if (completer_.selected() < end) {
                break;
            }
            first = end;
            used = 0.0f;
        }
        used += width;
    }
    for (std::size_t index = first; index < end; ++index) {
        ImGui::SameLine(0.0f, gap);
        if (index == completer_.selected()) {
            ImGui::TextColored(typed_color, "%s", candidates[index].c_str());
        } else {
            ImGui::TextUnformatted(candidates[index].c_str());
        }
    }
}

} // namespace cogs::debug
