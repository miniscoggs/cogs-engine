#include "cogs/game/error_ladder.h"

#include <doctest/doctest.h>

using cogs::game::ErrorLadder;
using cogs::game::RecoveryRung;

TEST_CASE("errors in quick succession climb to the last rung and stay there") {
    ErrorLadder ladder;
    CHECK(ladder.climb() == RecoveryRung::SkipHandler);
    ladder.advance(4.9);
    CHECK(ladder.climb() == RecoveryRung::RebuildScene);
    CHECK(ladder.climb() == RecoveryRung::RollBack);
    CHECK(ladder.climb() == RecoveryRung::ReturnToMenu);
    CHECK(ladder.climb() == RecoveryRung::GiveUp);
    CHECK(ladder.climb() == RecoveryRung::GiveUp);
}

TEST_CASE("an error some time after a rung uses it again, and one long after starts over") {
    ErrorLadder ladder;
    ladder.climb();
    REQUIRE(ladder.climb() == RecoveryRung::RebuildScene);
    ladder.advance(5.0);
    CHECK(ladder.climb() == RecoveryRung::RebuildScene);
    ladder.advance(29.0);
    CHECK(ladder.climb() == RecoveryRung::RebuildScene);
    ladder.advance(30.0);
    CHECK(ladder.climb() == RecoveryRung::SkipHandler);
}
