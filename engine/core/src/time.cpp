#include "cogs/core/time.h"

#include <SDL3/SDL_timer.h>

namespace cogs {

void Clock::reset() {
    start_ns_ = SDL_GetTicksNS();
    lap_start_ns_ = start_ns_;
}

std::uint64_t Clock::elapsed_ns() const { return SDL_GetTicksNS() - start_ns_; }

std::uint64_t Clock::lap_ns() {
    std::uint64_t now_ns = SDL_GetTicksNS();
    std::uint64_t lap = now_ns - lap_start_ns_;
    lap_start_ns_ = now_ns;
    return lap;
}

StepResult FixedStepper::advance(std::uint64_t frame_delta_ns) {
    // whole seconds apart so a huge delta (eg a laptop waking from sleep) cannot overflow
    std::uint64_t whole_seconds = frame_delta_ns / nanoseconds_per_second;
    accumulator_ += (frame_delta_ns % nanoseconds_per_second) * ticks_per_second_;
    std::uint64_t ticks_due =
        whole_seconds * ticks_per_second_ + accumulator_ / nanoseconds_per_second;
    accumulator_ %= nanoseconds_per_second;

    StepResult result;
    result.ticks = static_cast<std::uint32_t>(
        ticks_due < max_ticks_per_frame_ ? ticks_due : max_ticks_per_frame_);
    result.dropped_ticks = ticks_due - result.ticks;
    // whole seconds apart, as above
    result.dropped_ns =
        result.dropped_ticks / ticks_per_second_ * nanoseconds_per_second +
        result.dropped_ticks % ticks_per_second_ * nanoseconds_per_second / ticks_per_second_;
    result.frame_ns = frame_delta_ns;
    result.alpha = static_cast<double>(accumulator_) / nanoseconds_per_second;
    return result;
}

} // namespace cogs
