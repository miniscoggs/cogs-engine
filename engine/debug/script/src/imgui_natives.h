#pragma once

// Private to the script bridge: the ImGui calls scripts have, typed in
// packages/engine/src/debug/native.d.ts.

#include "cogs/game/runtime_module.h"

#include <cstdint>
#include <span>
#include <vector>

struct lua_State;

namespace cogs::debug {

enum class ScopeKind : std::uint8_t { Id, Disabled, Child, Tree, Indent, Table };

// Something a script has opened in the window it is drawing and must close, innermost first.
struct Scope {
    ScopeKind kind = ScopeKind::Id;
    float width = 0.0f;    // Indent: by how much
    int columns = 0;       // Table: how many
    bool has_rows = false; // Table: too late for its headers
};

// The module whose natives imgui_natives() are. ImGui is used only between begin_drawing() and
// end_drawing(), so what a script does wrong is a script error and never reaches ImGui's asserts.
class DrawingModule : public game::RuntimeModule {
  public:
    bool drawing() const { return drawing_; }
    void begin_drawing() { drawing_ = true; }
    void end_drawing(); // closes what a draw that threw left open

    std::vector<Scope> scopes; // open now, outermost first

  private:
    bool drawing_ = false;
};

void check_scopes_closed(lua_State *state, const DrawingModule &module); // or a script error

std::span<const game::ModuleNative> imgui_natives();

} // namespace cogs::debug
