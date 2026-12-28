#pragma once

#include <cstdint>

namespace cogs {

inline constexpr std::uint64_t nanoseconds_per_second = 1'000'000'000;
inline constexpr std::uint64_t nanoseconds_per_millisecond = 1'000'000;

// Monotonic real time in nanoseconds, from SDL's tick counter.
class Clock {
  public:
    Clock() { reset(); }

    void reset();
    std::uint64_t elapsed_ns() const; // since construction or the last reset()
    std::uint64_t lap_ns();           // since the previous lap, or the start for the first

  private:
    std::uint64_t start_ns_ = 0;
    std::uint64_t lap_start_ns_ = 0;
};

struct StepResult {
    std::uint32_t ticks = 0;         // fixed ticks to run this frame, at most max_ticks_per_frame
    std::uint64_t dropped_ticks = 0; // ticks that were due but skipped by the catch-up cap
    std::uint64_t dropped_ns = 0;    // the real time those ticks stood for
    std::uint64_t frame_ns = 0;      // the real time this frame advanced by
    double alpha = 0.0; // in [0, 1): how far real time is between the last tick and the next
};

// Turns uneven frame deltas into a whole number of fixed ticks plus an interpolation alpha.
// Time is passed in rather than read, so the stepper is deterministic under test.
class FixedStepper {
  public:
    FixedStepper(std::uint32_t ticks_per_second, std::uint32_t max_ticks_per_frame)
        : ticks_per_second_(ticks_per_second), max_ticks_per_frame_(max_ticks_per_frame) {}

    StepResult advance(std::uint64_t frame_delta_ns);

    std::uint32_t ticks_per_second() const { return ticks_per_second_; }
    std::uint32_t max_ticks_per_frame() const { return max_ticks_per_frame_; }
    double tick_seconds() const { return 1.0 / ticks_per_second_; }

  private:
    std::uint32_t ticks_per_second_;
    std::uint32_t max_ticks_per_frame_;
    // time not yet ticked, in ns x ticks_per_second so a tick is exactly one second's worth
    // and rates like 60 that do not divide a second in nanoseconds never drift
    std::uint64_t accumulator_ = 0;
};

} // namespace cogs
