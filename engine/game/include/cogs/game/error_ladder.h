#pragma once

#include <algorithm>

namespace cogs::game {

// How far to go to recover from a script error. Each rung costs the player more than the last.
enum class RecoveryRung : int {
    SkipHandler = 1, // what threw is skipped; views it took down are tried once more
    RebuildScene,    // the top scene's view is built again from the game's state
    RollBack,        // the game goes back to its last snapshot
    ReturnToMenu,    // files are saved and the game's own recover hook goes to its menu
    GiveUp,          // a report is saved, the engine says so without the script, and the app closes
};

// Which rung an error calls for: the next one when it comes soon after the last, the first after a
// good while without any, otherwise the same again.
class ErrorLadder {
  public:
    static constexpr double climb_seconds = 5.0;
    static constexpr double reset_seconds = 30.0;

    void advance(double seconds) { since_rung_ += seconds; }

    RecoveryRung climb() {
        if (rung_ == 0 || since_rung_ >= reset_seconds) {
            rung_ = 1;
        } else if (since_rung_ < climb_seconds) {
            rung_ = std::min(rung_ + 1, static_cast<int>(RecoveryRung::GiveUp));
        }
        since_rung_ = 0.0;
        return static_cast<RecoveryRung>(rung_);
    }

  private:
    int rung_ = 0; // 0 before the first error
    double since_rung_ = 0.0;
};

} // namespace cogs::game
