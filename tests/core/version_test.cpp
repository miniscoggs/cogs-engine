#include "cogs/core/version.h"

#include <doctest/doctest.h>

TEST_CASE("version reports the engine version") {
    CHECK(doctest::String(cogs::version()) == "0.0.1");
}
