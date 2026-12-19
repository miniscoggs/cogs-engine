#include "cogs/core/game_clock.h"

#include <cmath>

namespace cogs {

StepResult GameClock::advance(std::uint64_t frame_ns) {
    const bool step = step_requested_;
    step_requested_ = false;
    StepResult result;
    if (paused()) {
        result.ticks = step ? 1 : 0;
        result.alpha = alpha_;
    } else {
        play_time_ns_ += frame_ns;
        std::uint64_t scaled_ns = frame_ns;
        if (time_scale_ != 1.0) {
            // the fraction carries over, so a scale like 1/3 does not drift
            const double scaled =
                static_cast<double>(frame_ns) * time_scale_ + scaled_remainder_ns_;
            const double whole = std::floor(scaled);
            scaled_remainder_ns_ = scaled - whole;
            scaled_ns = static_cast<std::uint64_t>(whole);
        }
        result = stepper_.advance(scaled_ns);
        alpha_ = result.alpha;
    }
    result.frame_ns = frame_ns;
    tick_count_ += result.ticks;
    return result;
}

} // namespace cogs
