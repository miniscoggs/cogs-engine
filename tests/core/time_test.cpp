#include "cogs/core/time.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <random>

namespace {

constexpr std::uint64_t milliseconds = 1'000'000;
constexpr std::uint32_t uncapped = 1'000'000;

} // namespace

TEST_CASE("a frame delta becomes whole ticks plus a remainder") {
    cogs::FixedStepper stepper(100, uncapped); // 10 ms ticks

    cogs::StepResult one_tick = stepper.advance(10 * milliseconds);
    CHECK(one_tick.ticks == 1);
    CHECK(one_tick.dropped_ticks == 0);
    CHECK(one_tick.alpha == doctest::Approx(0.0));

    cogs::StepResult two_and_a_half = stepper.advance(25 * milliseconds);
    CHECK(two_and_a_half.ticks == 2);
    CHECK(two_and_a_half.alpha == doctest::Approx(0.5));

    cogs::StepResult carried = stepper.advance(5 * milliseconds); // completes the half tick
    CHECK(carried.ticks == 1);
    CHECK(carried.alpha == doctest::Approx(0.0));

    cogs::StepResult short_frame = stepper.advance(3 * milliseconds);
    CHECK(short_frame.ticks == 0);
    CHECK(short_frame.alpha == doctest::Approx(0.3));

    CHECK(stepper.advance(0).ticks == 0);
}

TEST_CASE("60 Hz ticks exactly 60 times a second although 1/60 s is not whole nanoseconds") {
    cogs::FixedStepper stepper(60, uncapped);
    CHECK(stepper.tick_seconds() == doctest::Approx(1.0 / 60.0));

    std::uint64_t ticks = 0;
    for (int frame = 0; frame < 3; ++frame) {
        ticks += stepper.advance(333'333'333).ticks; // three thirds of a second, 1 ns short
    }
    CHECK(ticks == 59);
    CHECK(stepper.advance(1).ticks == 1); // the missing nanosecond completes the 60th tick
}

TEST_CASE("alpha stays in [0, 1) for uneven frame deltas") {
    cogs::FixedStepper stepper(60, uncapped);
    std::mt19937 random(1234);
    for (int frame = 0; frame < 1000; ++frame) {
        double alpha = stepper.advance(random() % (40 * milliseconds)).alpha;
        CHECK(alpha >= 0.0);
        CHECK(alpha < 1.0);
    }
}

TEST_CASE("catch-up is capped and the dropped ticks are reported") {
    cogs::FixedStepper stepper(100, 4);

    cogs::StepResult stalled = stepper.advance(105 * milliseconds); // 10.5 ticks due
    CHECK(stalled.ticks == 4);
    CHECK(stalled.dropped_ticks == 6);
    CHECK(stalled.dropped_ns == 60 * milliseconds);
    CHECK(stalled.frame_ns == 105 * milliseconds);
    CHECK(stalled.alpha == doctest::Approx(0.5)); // the partial tick is kept, not dropped

    cogs::StepResult next = stepper.advance(15 * milliseconds); // nothing owed from the stall
    CHECK(next.ticks == 2);
    CHECK(next.dropped_ticks == 0);
    CHECK(next.dropped_ns == 0);
    CHECK(next.alpha == doctest::Approx(0.0));

    cogs::StepResult asleep = stepper.advance(3600 * cogs::nanoseconds_per_second); // an hour
    CHECK(asleep.ticks == 4);
    CHECK(asleep.dropped_ticks == 3600 * 100 - 4);
    CHECK(asleep.dropped_ns == 3600 * cogs::nanoseconds_per_second - 40 * milliseconds);

    // 60 does not divide a second in nanoseconds; a dropped tick is its share rounded down
    cogs::FixedStepper sixty(60, 1);
    CHECK(sixty.advance(2 * cogs::nanoseconds_per_second).dropped_ns ==
          (2 * 60 - 1) * cogs::nanoseconds_per_second / 60);
}

TEST_CASE("no drift over 10,000 uneven frames") {
    std::mt19937 random(42);
    for (std::uint32_t max_ticks : {uncapped, 2u}) {
        CAPTURE(max_ticks);
        cogs::FixedStepper stepper(60, max_ticks);
        std::uint64_t total_ns = 0;
        std::uint64_t ticks_run = 0;
        std::uint64_t ticks_dropped = 0;
        double alpha = 0.0;
        for (int frame = 0; frame < 10'000; ++frame) {
            std::uint64_t delta_ns = 1 + random() % (50 * milliseconds);
            total_ns += delta_ns;
            cogs::StepResult step = stepper.advance(delta_ns);
            ticks_run += step.ticks;
            ticks_dropped += step.dropped_ticks;
            alpha = step.alpha;
        }
        // every tick that fits in the elapsed time was either run or dropped, none lost or extra
        std::uint64_t scaled_total = total_ns * 60;
        CHECK(ticks_run + ticks_dropped == scaled_total / cogs::nanoseconds_per_second);
        double expected_alpha = static_cast<double>(scaled_total % cogs::nanoseconds_per_second) /
                                cogs::nanoseconds_per_second;
        CHECK(alpha == doctest::Approx(expected_alpha));
        if (max_ticks == uncapped) {
            CHECK(ticks_dropped == 0);
        } else {
            CHECK(ticks_dropped > 0);
        }
    }
}

TEST_CASE("the real clock never runs backwards") {
    cogs::Clock clock;
    std::uint64_t previous = clock.elapsed_ns();
    for (int sample = 0; sample < 100; ++sample) {
        std::uint64_t now = clock.elapsed_ns();
        CHECK(now >= previous);
        previous = now;
    }
    clock.lap_ns();
    CHECK(clock.lap_ns() <= clock.elapsed_ns());
}
