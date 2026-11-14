#include "cogs/core/version.h"

#include <doctest/doctest.h>

TEST_CASE("version reports the Foundation 1 version") {
    CHECK(doctest::String(cogs::version()) == "0.0.0-f1");
}
