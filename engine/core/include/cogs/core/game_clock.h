#pragma once

#include "cogs/core/time.h"

#include <cstdint>

namespace cogs {

// Why a game is paused. A game runs only while no reason holds.
enum class PauseReason : std::uint8_t { Tactical, Menu, Background, Debug };

// A real-time game's clock: a FixedStepper behind pause reasons, a time scale and single steps.
// Real time is multiplied by the scale before it is divided into ticks. While paused no time
// reaches the stepper, so a long pause never turns into catch-up ticks, and alpha holds its last
// value so nothing jumps on resume. Time is passed in, as with FixedStepper.
class GameClock {
  public:
    GameClock(std::uint32_t ticks_per_second, std::uint32_t max_ticks_per_frame)
        : stepper_(ticks_per_second, max_ticks_per_frame) {}

    // `frame_ns` is the frame's unscaled real time. The result's frame_ns is that real time too.
    StepResult advance(std::uint64_t frame_ns);

    // Adding a reason already held, or removing one not held, does nothing.
    void pause(PauseReason reason) { pause_reasons_ |= bit(reason); }
    void resume(PauseReason reason) { pause_reasons_ &= static_cast<std::uint8_t>(~bit(reason)); }
    bool paused() const { return pause_reasons_ != 0; }
    bool paused_for(PauseReason reason) const { return (pause_reasons_ & bit(reason)) != 0; }
    std::uint8_t pause_reasons() const { return pause_reasons_; } // bit n for PauseReason n

    // 1 is real time, 0.5 half speed. Negative or NaN is taken as 0, which runs no ticks but does
    // not count as paused.
    void set_time_scale(double scale) { time_scale_ = scale > 0.0 ? scale : 0.0; }
    double time_scale() const { return time_scale_; }

    // The next advance() while paused runs exactly one tick. Ignored, and dropped, while running.
    void request_step() { step_requested_ = true; }

    // Takes over another clock's pause reasons, time scale, tick count and play time, eg across a
    // script reload; this clock keeps its own tick rate and starts its next tick afresh.
    void continue_from(const GameClock &previous) {
        pause_reasons_ = previous.pause_reasons_;
        time_scale_ = previous.time_scale_;
        tick_count_ = previous.tick_count_;
        play_time_ns_ = previous.play_time_ns_;
    }

    // Goes on from saved values, eg in a later run; the pause reasons stay as they are.
    void continue_at(std::uint64_t tick_count, std::uint64_t play_time_ns, double time_scale) {
        tick_count_ = tick_count;
        play_time_ns_ = play_time_ns;
        set_time_scale(time_scale);
    }

    std::uint64_t tick_count() const { return tick_count_; }     // ticks run so far
    std::uint64_t play_time_ns() const { return play_time_ns_; } // unscaled, unpaused real time
    double tick_seconds() const { return stepper_.tick_seconds(); }
    std::uint32_t ticks_per_second() const { return stepper_.ticks_per_second(); }

  private:
    static std::uint8_t bit(PauseReason reason) {
        return static_cast<std::uint8_t>(1u << static_cast<unsigned>(reason));
    }

    FixedStepper stepper_;
    std::uint8_t pause_reasons_ = 0;
    double time_scale_ = 1.0;
    double scaled_remainder_ns_ = 0.0; // the fraction of a nanosecond scaling left over
    bool step_requested_ = false;
    double alpha_ = 0.0;
    std::uint64_t tick_count_ = 0;
    std::uint64_t play_time_ns_ = 0;
};

} // namespace cogs
