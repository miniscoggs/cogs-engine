#include "imgui_natives.h"

#include "cogs/game/native_args.h"

#include <imgui.h>
#include <imgui_stdlib.h>
#include <lauxlib.h>
#include <lua.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace cogs::debug {

namespace {

constexpr int most_columns = 511;               // ImGui's own limit
constexpr double most_whole = 9007199254740992; // 2^53, past which a double skips whole numbers
constexpr const char *number_format = "%.3f";

struct ScopeNames {
    const char *opener;
    const char *closer;
};

ScopeNames names_of(ScopeKind kind) {
    switch (kind) {
    case ScopeKind::Id:
        return {"pushId", "popId"};
    case ScopeKind::Disabled:
        return {"beginDisabled", "endDisabled"};
    case ScopeKind::Child:
        return {"beginChild", "endChild"};
    case ScopeKind::Tree:
        return {"treeNode", "treePop"};
    case ScopeKind::Indent:
        return {"indent", "unindent"};
    case ScopeKind::Table:
        return {"beginTable", "endTable"};
    }
    return {"", ""};
}

void close_scope(const Scope &scope) {
    switch (scope.kind) {
    case ScopeKind::Id:
        ImGui::PopID();
        break;
    case ScopeKind::Disabled:
        ImGui::EndDisabled();
        break;
    case ScopeKind::Child:
        ImGui::EndChild();
        break;
    case ScopeKind::Tree:
        ImGui::TreePop();
        break;
    case ScopeKind::Indent:
        ImGui::Unindent(scope.width);
        break;
    case ScopeKind::Table:
        ImGui::EndTable();
        break;
    }
}

// Every native here begins with this: ImGui may be used only while a display draws.
DrawingModule &drawing(lua_State *state) {
    auto &module = static_cast<DrawingModule &>(game::native_module(state));
    if (!module.drawing()) {
        luaL_error(state, "ImGui can be called only from a display's draw, while it is shown");
    }
    return module;
}

template <ScopeKind kind> int close_native(lua_State *state) {
    DrawingModule &module = drawing(state);
    if (module.scopes.empty()) {
        return luaL_error(state, "%s: there is no %s to close", names_of(kind).closer,
                          names_of(kind).opener);
    }
    if (module.scopes.back().kind != kind) {
        return luaL_error(state, "%s: the %s inside must be closed by %s first",
                          names_of(kind).closer, names_of(module.scopes.back().kind).opener,
                          names_of(module.scopes.back().kind).closer);
    }
    close_scope(module.scopes.back());
    module.scopes.pop_back();
    return 0;
}

// The table that rows and columns go to.
Scope &current_table(lua_State *state, const char *call) {
    std::vector<Scope> &scopes = drawing(state).scopes;
    for (std::size_t index = scopes.size(); index > 0; --index) {
        Scope &scope = scopes[index - 1];
        if (scope.kind == ScopeKind::Table) {
            return scope;
        }
        if (scope.kind == ScopeKind::Child) {
            break; // which has a layout of its own
        }
    }
    luaL_error(state, "%s: not inside a beginTable that returned true", call);
    return scopes.front(); // never reached
}

// A name ImGui knows a control by, which it asserts is there.
const char *check_label(lua_State *state, int index) {
    const char *label = luaL_checkstring(state, index);
    luaL_argcheck(state, label[0] != '\0', index, "must not be empty; write ##name to show none");
    return label;
}

float optional_length(lua_State *state, int index) {
    const double length = luaL_optnumber(state, index, 0.0);
    luaL_argcheck(state, std::abs(length) <= most_whole, index, "is not a length");
    return static_cast<float>(length);
}

std::int64_t check_whole(lua_State *state, int index) {
    const double number = luaL_checknumber(state, index);
    luaL_argcheck(state, std::abs(number) <= most_whole, index, "is out of range"); // or not finite
    return static_cast<std::int64_t>(std::floor(number));
}

// A limit of a control's; ImGui asserts that it is within half a double's range.
double check_limit(lua_State *state, int index) {
    const double number = luaL_checknumber(state, index);
    luaL_argcheck(state, std::abs(number) <= DBL_MAX / 2, index, "is out of range");
    return number;
}

// Returns the number a control gave, or the script's own, exactly as it was, when not edited.
int return_edited(lua_State *state, bool edited, std::int64_t value) {
    if (edited) {
        lua_pushinteger(state, value);
    } else {
        lua_pushvalue(state, 2);
    }
    return 1;
}

int return_edited(lua_State *state, bool edited, double value) {
    if (edited) {
        lua_pushnumber(state, value);
    } else {
        lua_pushvalue(state, 2);
    }
    return 1;
}

int imgui_text(lua_State *state) {
    drawing(state);
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, 1, &length);
    ImGui::TextUnformatted(text, text + length);
    return 0;
}

int imgui_text_colored(lua_State *state) {
    drawing(state);
    ImVec4 color;
    color.x = static_cast<float>(luaL_checknumber(state, 1));
    color.y = static_cast<float>(luaL_checknumber(state, 2));
    color.z = static_cast<float>(luaL_checknumber(state, 3));
    color.w = static_cast<float>(luaL_checknumber(state, 4));
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, 5, &length);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text, text + length);
    ImGui::PopStyleColor();
    return 0;
}

int imgui_text_wrapped(lua_State *state) {
    drawing(state);
    std::size_t length = 0;
    const char *text = luaL_checklstring(state, 1, &length);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text, text + length);
    ImGui::PopTextWrapPos();
    return 0;
}

int imgui_separator(lua_State *state) {
    drawing(state);
    ImGui::Separator();
    return 0;
}

int imgui_same_line(lua_State *state) {
    drawing(state);
    ImGui::SameLine();
    return 0;
}

int imgui_spacing(lua_State *state) {
    drawing(state);
    ImGui::Spacing();
    return 0;
}

int imgui_indent(lua_State *state) {
    DrawingModule &module = drawing(state);
    Scope scope;
    scope.kind = ScopeKind::Indent;
    scope.width = optional_length(state, 1);
    ImGui::Indent(scope.width);
    module.scopes.push_back(scope);
    return 0;
}

int imgui_push_id(lua_State *state) {
    DrawingModule &module = drawing(state);
    std::size_t length = 0;
    const char *id = luaL_checklstring(state, 1, &length); // a number is read as its text
    ImGui::PushID(id, id + length);
    module.scopes.push_back({ScopeKind::Id});
    return 0;
}

int imgui_begin_disabled(lua_State *state) {
    DrawingModule &module = drawing(state);
    ImGui::BeginDisabled(lua_toboolean(state, 1) != 0);
    module.scopes.push_back({ScopeKind::Disabled});
    return 0;
}

// imgui_begin_child(name, width, height, border)
int imgui_begin_child(lua_State *state) {
    DrawingModule &module = drawing(state);
    const char *name = check_label(state, 1);
    const ImVec2 size(optional_length(state, 2), optional_length(state, 3));
    ImGui::BeginChild(name, size,
                      lua_toboolean(state, 4) != 0 ? ImGuiChildFlags_Borders : ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoSavedSettings);
    module.scopes.push_back({ScopeKind::Child}); // closed whether or not any of it is visible
    return 0;
}

int imgui_tooltip(lua_State *state) {
    drawing(state);
    ImGui::SetItemTooltip("%s", luaL_checkstring(state, 1));
    return 0;
}

int imgui_button(lua_State *state) {
    drawing(state);
    lua_pushboolean(state, ImGui::Button(check_label(state, 1)) ? 1 : 0);
    return 1;
}

int imgui_small_button(lua_State *state) {
    drawing(state);
    lua_pushboolean(state, ImGui::SmallButton(check_label(state, 1)) ? 1 : 0);
    return 1;
}

int imgui_checkbox(lua_State *state) {
    drawing(state);
    luaL_checktype(state, 2, LUA_TBOOLEAN);
    bool value = lua_toboolean(state, 2) != 0;
    ImGui::Checkbox(check_label(state, 1), &value);
    lua_pushboolean(state, value ? 1 : 0);
    return 1;
}

// imgui_slider_number(label, value, min, max, whole)
int imgui_slider_number(lua_State *state) {
    drawing(state);
    const char *label = check_label(state, 1);
    if (lua_toboolean(state, 5) != 0) {
        std::int64_t value = check_whole(state, 2);
        const std::int64_t least = check_whole(state, 3);
        const std::int64_t most = check_whole(state, 4);
        const bool edited = ImGui::SliderScalar(label, ImGuiDataType_S64, &value, &least, &most,
                                                nullptr, ImGuiSliderFlags_AlwaysClamp);
        return return_edited(state, edited, value);
    }
    double value = luaL_checknumber(state, 2);
    const double least = check_limit(state, 3);
    const double most = check_limit(state, 4);
    const bool edited = ImGui::SliderScalar(label, ImGuiDataType_Double, &value, &least, &most,
                                            number_format, ImGuiSliderFlags_AlwaysClamp);
    return return_edited(state, edited, value);
}

// imgui_drag_number(label, value, speed, min, max, whole), with nil for no limit
int imgui_drag_number(lua_State *state) {
    drawing(state);
    const char *label = check_label(state, 1);
    const float speed = static_cast<float>(check_limit(state, 3));
    const bool has_least = !lua_isnoneornil(state, 4);
    const bool has_most = !lua_isnoneornil(state, 5);
    if (lua_toboolean(state, 6) != 0) {
        std::int64_t value = check_whole(state, 2);
        const std::int64_t least = has_least ? check_whole(state, 4) : 0;
        const std::int64_t most = has_most ? check_whole(state, 5) : 0;
        const bool edited = ImGui::DragScalar(
            label, ImGuiDataType_S64, &value, speed, has_least ? &least : nullptr,
            has_most ? &most : nullptr, nullptr, ImGuiSliderFlags_AlwaysClamp);
        return return_edited(state, edited, value);
    }
    double value = luaL_checknumber(state, 2);
    const double least = has_least ? check_limit(state, 4) : 0.0;
    const double most = has_most ? check_limit(state, 5) : 0.0;
    const bool edited = ImGui::DragScalar(
        label, ImGuiDataType_Double, &value, speed, has_least ? &least : nullptr,
        has_most ? &most : nullptr, number_format, ImGuiSliderFlags_AlwaysClamp);
    return return_edited(state, edited, value);
}

// imgui_input_number(label, value, step, whole), with 0 for no step buttons
int imgui_input_number(lua_State *state) {
    drawing(state);
    const char *label = check_label(state, 1);
    if (lua_toboolean(state, 4) != 0) {
        std::int64_t value = check_whole(state, 2);
        const std::int64_t step = check_whole(state, 3);
        const bool edited =
            ImGui::InputScalar(label, ImGuiDataType_S64, &value, step != 0 ? &step : nullptr);
        return return_edited(state, edited, value);
    }
    double value = luaL_checknumber(state, 2);
    const double step = check_limit(state, 3);
    const bool edited = ImGui::InputScalar(label, ImGuiDataType_Double, &value,
                                           step != 0.0 ? &step : nullptr, nullptr, number_format);
    return return_edited(state, edited, value);
}

int imgui_input_text(lua_State *state) {
    drawing(state);
    const char *label = check_label(state, 1);
    std::string value = luaL_checkstring(state, 2);
    ImGui::InputText(label, &value);
    lua_pushlstring(state, value.data(), value.size());
    return 1;
}

// The length of the list at an argument whose every entry has the type; a script error otherwise.
lua_Integer check_list(lua_State *state, int index, int type) {
    luaL_checktype(state, index, LUA_TTABLE);
    const lua_Integer count = luaL_len(state, index);
    for (lua_Integer position = 1; position <= count; ++position) {
        if (lua_geti(state, index, position) != type) {
            luaL_error(state, "entry %d of the list is a %s, not a %s", static_cast<int>(position),
                       luaL_typename(state, -1), lua_typename(state, type));
        }
        lua_pop(state, 1);
    }
    return count;
}

// imgui_combo(label, value, choices)
int imgui_combo(lua_State *state) {
    drawing(state);
    const char *label = check_label(state, 1);
    const std::string value = luaL_checkstring(state, 2);
    const lua_Integer count = check_list(state, 3, LUA_TSTRING);
    lua_settop(state, 3);
    lua_pushvalue(state, 2); // the answer, unless another is picked
    if (ImGui::BeginCombo(label, value.c_str())) {
        for (lua_Integer position = 1; position <= count; ++position) {
            lua_geti(state, 3, position);
            const char *choice = lua_tostring(state, -1);
            const bool selected = value == choice;
            ImGui::PushID(static_cast<int>(position));
            if (ImGui::Selectable(choice, selected)) {
                lua_copy(state, -1, 4);
            }
            ImGui::PopID();
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
            lua_pop(state, 1);
        }
        ImGui::EndCombo();
    }
    return 1;
}

ImGuiTreeNodeFlags tree_flags(lua_State *state) {
    return lua_toboolean(state, 2) != 0 ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
}

// imgui_tree_node(label, open at first)
int imgui_tree_node(lua_State *state) {
    DrawingModule &module = drawing(state);
    const bool open = ImGui::TreeNodeEx(check_label(state, 1), tree_flags(state));
    if (open) {
        module.scopes.push_back({ScopeKind::Tree});
    }
    lua_pushboolean(state, open ? 1 : 0);
    return 1;
}

// imgui_collapsing_header(label, open at first)
int imgui_collapsing_header(lua_State *state) {
    drawing(state);
    const bool open = ImGui::CollapsingHeader(check_label(state, 1), tree_flags(state));
    lua_pushboolean(state, open ? 1 : 0);
    return 1;
}

int imgui_begin_table(lua_State *state) {
    DrawingModule &module = drawing(state);
    const char *name = check_label(state, 1);
    const std::int64_t columns = check_whole(state, 2);
    luaL_argcheck(state, columns >= 1 && columns <= most_columns, 2, "must be from 1 to 511");
    const bool visible = ImGui::BeginTable(
        name, static_cast<int>(columns),
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
            ImGuiTableFlags_NoSavedSettings);
    if (visible) {
        Scope scope;
        scope.kind = ScopeKind::Table;
        scope.columns = static_cast<int>(columns);
        module.scopes.push_back(scope);
    }
    lua_pushboolean(state, visible ? 1 : 0);
    return 1;
}

int imgui_table_headers(lua_State *state) {
    Scope &table = current_table(state, "tableHeaders");
    const lua_Integer count = check_list(state, 1, LUA_TSTRING);
    if (table.has_rows) {
        return luaL_error(state, "tableHeaders: must come before the table's rows");
    }
    if (count > table.columns) {
        return luaL_error(state, "tableHeaders: %d names for %d columns", static_cast<int>(count),
                          table.columns);
    }
    table.has_rows = true;
    for (lua_Integer position = 1; position <= count; ++position) {
        lua_geti(state, 1, position);
        ImGui::TableSetupColumn(lua_tostring(state, -1));
        lua_pop(state, 1);
    }
    ImGui::TableHeadersRow();
    return 0;
}

int imgui_table_next_row(lua_State *state) {
    current_table(state, "tableNextRow").has_rows = true;
    ImGui::TableNextRow();
    return 0;
}

int imgui_table_next_column(lua_State *state) {
    current_table(state, "tableNextColumn").has_rows = true;
    ImGui::TableNextColumn();
    return 0;
}

// imgui_plot_lines(label, values, min, max, height), with nil for a limit taken from the values
int imgui_plot_lines(lua_State *state) {
    drawing(state);
    const char *label = check_label(state, 1);
    const lua_Integer count = check_list(state, 2, LUA_TNUMBER);
    const auto limit = [state](int index) {
        return lua_isnoneornil(state, index) ? FLT_MAX // which is how ImGui is told so
                                             : static_cast<float>(luaL_checknumber(state, index));
    };
    const float least = limit(3);
    const float most = limit(4);
    const ImVec2 size(0.0f, optional_length(state, 5));
    std::vector<float> values;
    values.reserve(static_cast<std::size_t>(count));
    for (lua_Integer position = 1; position <= count; ++position) {
        lua_geti(state, 2, position);
        const double value = lua_tonumber(state, -1);
        lua_pop(state, 1);
        values.push_back(std::abs(value) < FLT_MAX ? static_cast<float>(value)
                                                   : std::numeric_limits<float>::quiet_NaN());
    }
    ImGui::PlotLines(label, values.data(), static_cast<int>(values.size()), 0, nullptr, least, most,
                     size);
    return 0;
}

constexpr game::ModuleNative native_functions[] = {
    {"imgui_text", imgui_text},
    {"imgui_text_colored", imgui_text_colored},
    {"imgui_text_wrapped", imgui_text_wrapped},
    {"imgui_separator", imgui_separator},
    {"imgui_same_line", imgui_same_line},
    {"imgui_spacing", imgui_spacing},
    {"imgui_indent", imgui_indent},
    {"imgui_unindent", close_native<ScopeKind::Indent>},
    {"imgui_push_id", imgui_push_id},
    {"imgui_pop_id", close_native<ScopeKind::Id>},
    {"imgui_begin_disabled", imgui_begin_disabled},
    {"imgui_end_disabled", close_native<ScopeKind::Disabled>},
    {"imgui_begin_child", imgui_begin_child},
    {"imgui_end_child", close_native<ScopeKind::Child>},
    {"imgui_tooltip", imgui_tooltip},
    {"imgui_button", imgui_button},
    {"imgui_small_button", imgui_small_button},
    {"imgui_checkbox", imgui_checkbox},
    {"imgui_slider_number", imgui_slider_number},
    {"imgui_drag_number", imgui_drag_number},
    {"imgui_input_number", imgui_input_number},
    {"imgui_input_text", imgui_input_text},
    {"imgui_combo", imgui_combo},
    {"imgui_tree_node", imgui_tree_node},
    {"imgui_tree_pop", close_native<ScopeKind::Tree>},
    {"imgui_collapsing_header", imgui_collapsing_header},
    {"imgui_begin_table", imgui_begin_table},
    {"imgui_table_headers", imgui_table_headers},
    {"imgui_table_next_row", imgui_table_next_row},
    {"imgui_table_next_column", imgui_table_next_column},
    {"imgui_end_table", close_native<ScopeKind::Table>},
    {"imgui_plot_lines", imgui_plot_lines},
};

} // namespace

void DrawingModule::end_drawing() {
    while (!scopes.empty()) {
        close_scope(scopes.back());
        scopes.pop_back();
    }
    drawing_ = false;
}

void check_scopes_closed(lua_State *state, const DrawingModule &module) {
    if (!module.scopes.empty()) {
        const ScopeNames names = names_of(module.scopes.back().kind);
        luaL_error(state, "draw ended with a %s not closed by %s", names.opener, names.closer);
    }
}

std::span<const game::ModuleNative> imgui_natives() { return native_functions; }

} // namespace cogs::debug
