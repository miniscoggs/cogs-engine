#include "cogs/script/source_map.h"

#include <doctest/doctest.h>

#include <ostream> // doctest prints string_view through operator<<
#include <string>

namespace {

cogs::script::SourceMap parse_map(std::string_view json, std::string_view directory = "game/out") {
    std::string error;
    std::optional<cogs::script::SourceMap> map =
        cogs::script::SourceMap::parse(json, directory, error);
    INFO(error);
    REQUIRE(map.has_value());
    return *map;
}

} // namespace

TEST_CASE("a line maps to its first segment, even one that starts after column 0") {
    // line 3 starts at column 4 ("I") on a.ts line 1; line 4 is "ACCA", deltas from the segment
    // before it: source +1, line +1, so b.ts line 3
    cogs::script::SourceMap map = parse_map(
        R"({"version":3,"sources":["../src/a.ts","../src/b.ts"],"mappings":";;IAAA,EACA;ACCA"})");

    CHECK_FALSE(map.lookup(1).has_value());
    std::optional<cogs::script::SourceLocation> third = map.lookup(3);
    REQUIRE(third.has_value());
    CHECK(third->source == "game/src/a.ts");
    CHECK(third->line == 1);
    std::optional<cogs::script::SourceLocation> fourth = map.lookup(4);
    REQUIRE(fourth.has_value());
    CHECK(fourth->source == "game/src/b.ts");
    CHECK(fourth->line == 3);
    CHECK_FALSE(map.lookup(5).has_value());
    CHECK_FALSE(map.lookup(0).has_value());

    // the opening line of a multi-line call, unmapped, takes the next line's mapping
    std::optional<cogs::script::SourceLocation> second = map.lookup(2);
    REQUIRE(second.has_value());
    CHECK(second->line == 1);
}

TEST_CASE("sources resolve against the source root and the map's directory") {
    cogs::script::SourceMap map = parse_map(
        R"({"version":3,"sourceRoot":"../","sources":["./lib/./c.ts","../../../d.ts"],"mappings":"AAAA"})",
        "apps\\demo/build");
    CHECK(map.sources()[0] == "apps/demo/lib/c.ts");
    CHECK(map.sources()[1] == "../d.ts");
}

TEST_CASE("sources stay relative when the map has no directory") {
    // a bundle run from its own directory: cogs_headless passes an empty directory
    cogs::script::SourceMap map = parse_map(
        R"({"version":3,"sources":["../../src/a.ts","b.ts"],"mappings":"AAAA"})", "");
    CHECK(map.sources()[0] == "../../src/a.ts");
    CHECK(map.sources()[1] == "b.ts");
}

TEST_CASE("rewrite replaces mapped chunk lines and leaves the rest") {
    cogs::script::SourceMap map =
        parse_map(R"({"version":3,"sources":["../src/a.ts"],"mappings":";;AAAA;AACA"})");

    CHECK(map.rewrite("main.lua:3: bad\n\tmain.lua:4: in function 'f'\n\tmain.lua:1: in main chunk",
                      "main.lua") ==
          "game/src/a.ts:1: bad\n\tgame/src/a.ts:2: in function 'f'\n\tmain.lua:1: in main chunk");
    CHECK(map.rewrite("other.lua:2: main.lua", "main.lua") == "other.lua:2: main.lua");
}

TEST_CASE("malformed maps are rejected with a reason") {
    std::string error;
    CHECK_FALSE(cogs::script::SourceMap::parse("[]", "", error).has_value());
    CHECK_FALSE(error.empty());
    CHECK_FALSE(cogs::script::SourceMap::parse(
                    R"({"version":2,"sources":[],"mappings":""})", "", error)
                    .has_value());
    CHECK_FALSE(cogs::script::SourceMap::parse(
                    R"({"version":3,"sources":["a.ts"],"mappings":"AC!A"})", "", error)
                    .has_value());
    CHECK_FALSE(cogs::script::SourceMap::parse(
                    R"({"version":3,"sources":["a.ts"],"mappings":"ACAA"})", "", error)
                    .has_value()); // source index 1 of 1
}
