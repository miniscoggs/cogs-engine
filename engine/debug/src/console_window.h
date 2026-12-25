#pragma once

#include "cogs/debug/commands.h"
#include "cogs/debug/console_state.h"

#include <string>

namespace cogs::debug {

// The console's window, across the top of the screen: what commands printed, the input line and,
// under it, what Tab offers.
class ConsoleWindow {
  public:
    static float height(); // in ImGui's units
    static int prepare();  // as DebugWindow::prepare
    void draw(CommandRegistry &commands, ConsoleState &state);

  private:
    void draw_candidates() const;

    std::string line_;
    LineCompleter completer_;
};

} // namespace cogs::debug
