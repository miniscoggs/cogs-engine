#include "cogs/core/game_clock.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <random>

using cogs::GameClock;
using cogs::PauseReason;
using cogs::StepResult;

namespace {

constexpr std::uint64_t milliseconds = 1'000'000;
constexpr std::uint64_t second = cogs::nanoseconds_per_second;
constexpr std::uint32_t uncapped = 1'000'000;

} // namespace

TEST_CASE("a running game clock ticks as its stepper would") {
    GameClock clock(100, uncapped);
    cogs::FixedStepper stepper(100, uncapped);
    std::mt19937 random(7);
    for (int frame = 0; frame < 200; ++frame) {
        const std::uint64_t delta = random() % (30 * milliseconds);
        const StepResult expected = stepper.advance(delta);
        const StepResult actual = clock.advance(delta);
        CHECK(actual.ticks == expected.ticks);
        CHECK(actual.alpha == expected.alpha);
        CHECK(actual.frame_ns == delta);
    }
    CHECK_FALSE(clock.paused());
    CHECK(clock.time_scale() == 1.0);
}

TEST_CASE("the game is paused while any reason holds, and runs once none does") {
    GameClock clock(100, uncapped);
    clock.pause(PauseReason::Menu);
    clock.pause(PauseReason::Debug);
    clock.pause(PauseReason::Menu); // already held
    CHECK(clock.paused());
    CHECK(clock.paused_for(PauseReason::Menu));
    CHECK(clock.paused_for(PauseReason::Debug));
    CHECK_FALSE(clock.paused_for(PauseReason::Tactical));
    CHECK(clock.pause_reasons() == ((1u << 1) | (1u << 3)));

    clock.resume(PauseReason::Menu);
    clock.resume(PauseReason::Background); // never held
    CHECK(clock.paused());
    CHECK(clock.advance(50 * milliseconds).ticks == 0);
    clock.resume(PauseReason::Debug);
    CHECK_FALSE(clock.paused());
    CHECK(clock.advance(50 * milliseconds).ticks == 5);
}

TEST_CASE("paused time never becomes catch-up ticks, alpha holds and play time stops") {
    GameClock clock(100, 8);
    StepResult before = clock.advance(25 * milliseconds); // two and a half ticks
    CHECK(before.ticks == 2);
    CHECK(before.alpha == doctest::Approx(0.5));
    CHECK(clock.play_time_ns() == 25 * milliseconds);

    clock.pause(PauseReason::Background);
    for (int frame = 0; frame < 10; ++frame) {
        StepResult paused = clock.advance(second); // a whole second each frame
        CHECK(paused.ticks == 0);
        CHECK(paused.dropped_ticks == 0);
        CHECK(paused.alpha == doctest::Approx(0.5));
        CHECK(paused.frame_ns == second);
    }
    CHECK(clock.play_time_ns() == 25 * milliseconds);
    CHECK(clock.tick_count() == 2);

    clock.resume(PauseReason::Background);
    StepResult after = clock.advance(5 * milliseconds); // completes the half tick, no more
    CHECK(after.ticks == 1);
    CHECK(after.dropped_ticks == 0);
    CHECK(after.alpha == doctest::Approx(0.0));
    CHECK(clock.tick_count() == 3);
    CHECK(clock.play_time_ns() == 30 * milliseconds);
}

TEST_CASE("time scale multiplies real time before it becomes ticks, without drift") {
    GameClock half(60, uncapped);
    half.set_time_scale(0.5);
    std::uint64_t ticks = 0;
    for (int frame = 0; frame < 60; ++frame) {
        ticks += half.advance(second / 60 + 1).ticks; // a second of real time, just over
    }
    CHECK(ticks == 30);
    CHECK(half.play_time_ns() == 60 * (second / 60 + 1)); // play time is real time

    GameClock double_speed(60, uncapped);
    double_speed.set_time_scale(2.0);
    CHECK(double_speed.advance(second).ticks == 120);

    // a third does not divide a nanosecond; the remainder carries, so 3 s of real time is 1 s
    GameClock third(1000, uncapped);
    third.set_time_scale(1.0 / 3.0);
    ticks = 0;
    for (int frame = 0; frame < 3000; ++frame) {
        ticks += third.advance(milliseconds).ticks;
    }
    CHECK(ticks >= 999); // within the last fraction of a nanosecond of exactly 1000
    CHECK(ticks <= 1000);

    GameClock stopped(60, uncapped);
    stopped.set_time_scale(-1.0);
    CHECK(stopped.time_scale() == 0.0);
    CHECK(stopped.advance(second).ticks == 0);
    CHECK_FALSE(stopped.paused());
    CHECK(stopped.play_time_ns() == second);
}

TEST_CASE("a clock goes on from saved values and keeps its own pauses") {
    GameClock clock(100, uncapped);
    clock.pause(PauseReason::Menu);
    clock.continue_at(40, 7 * milliseconds, 0.5);
    CHECK(clock.tick_count() == 40);
    CHECK(clock.play_time_ns() == 7 * milliseconds);
    CHECK(clock.time_scale() == 0.5);
    CHECK(clock.paused_for(PauseReason::Menu));
    clock.resume(PauseReason::Menu);
    clock.advance(20 * milliseconds);
    CHECK(clock.tick_count() == 41);
}

TEST_CASE("a step request runs exactly one tick while paused and is dropped while running") {
    GameClock clock(100, uncapped);
    clock.advance(15 * milliseconds);
    clock.pause(PauseReason::Tactical);
    clock.request_step();
    StepResult stepped = clock.advance(16 * milliseconds);
    CHECK(stepped.ticks == 1);
    CHECK(stepped.alpha == doctest::Approx(0.5));
    CHECK(clock.advance(16 * milliseconds).ticks == 0); // one step per request
    clock.request_step();
    clock.request_step(); // requests do not add up
    CHECK(clock.advance(0).ticks == 1);
    CHECK(clock.advance(0).ticks == 0);
    CHECK(clock.tick_count() == 3);
    CHECK(clock.play_time_ns() == 15 * milliseconds);

    clock.resume(PauseReason::Tactical);
    clock.request_step();
    CHECK(clock.advance(5 * milliseconds).ticks == 1); // the half tick completing, no extra
    clock.pause(PauseReason::Tactical);
    CHECK(clock.advance(0).ticks == 0); // the request was dropped, not saved for the pause
}
