#include "cogs/core/asset_id.h"

#include <doctest/doctest.h>

#include <string>
#include <unordered_set>

using namespace cogs::literals;
using cogs::AssetId;

// constant expressions, so the build fails if the literal stops being constexpr
static_assert("sprites/cog"_asset.value() == cogs::fnv1a64("sprites/cog"));
static_assert("sprites/cog.png"_asset == "sprites/cog"_asset);
static_assert(!"sprites/cog"_asset.is_null());
constexpr AssetId compile_time_id = "Sprites\\Cog.PNG"_asset;
static_assert(compile_time_id == "sprites/cog"_asset);

TEST_CASE("fnv1a64 matches the published test vectors") {
    CHECK(cogs::fnv1a64("") == 0xcbf29ce484222325ull);
    CHECK(cogs::fnv1a64("a") == 0xaf63dc4c8601ec8cull);
    CHECK(cogs::fnv1a64("foobar") == 0x85944171f73967e8ull);
}

TEST_CASE("an asset id is the fnv1a64 hash of the normalised path") {
    CHECK("foobar"_asset.value() == 0x85944171f73967e8ull);
    CHECK("FooBar.txt"_asset.value() == 0x85944171f73967e8ull);
    CHECK("sprites/cog.png"_asset.value() == cogs::fnv1a64("sprites/cog"));
}

TEST_CASE("the literal and the runtime constructor agree") {
    std::string path = "sprites"; // built at run time so it cannot fold to a constant
    path += '/';
    path += "cog.png";
    const AssetId runtime(path);
    CHECK(runtime == "sprites/cog.png"_asset);
    CHECK(runtime.value() == compile_time_id.value());
}

TEST_CASE("different paths give different ids") {
    const AssetId ids[] = {"sprites/cog"_asset, "sprites/cogs"_asset,    "sprite/cog"_asset,
                           "audio/cog"_asset,   "cog"_asset,             "sprites/cog/a"_asset,
                           ""_asset,            "sprites.v2/cog"_asset};
    std::unordered_set<AssetId> seen;
    for (AssetId id : ids) {
        CHECK(seen.insert(id).second);
    }
}

TEST_CASE("extension, slash direction and case do not change the id") {
    const AssetId expected = "fonts/ui/body"_asset;
    CHECK(AssetId("fonts/ui/body.json") == expected);
    CHECK(AssetId("fonts/ui/body.png") == expected);
    CHECK(AssetId("fonts\\ui\\body.png") == expected);
    CHECK(AssetId("fonts/ui\\body") == expected);
    CHECK(AssetId("FONTS/UI/Body.PNG") == expected);
}

TEST_CASE("only the last extension of the final component is dropped") {
    CHECK("archive.tar.gz"_asset.value() == cogs::fnv1a64("archive.tar"));
    CHECK("archive.tar.gz"_asset != "archive"_asset);
    CHECK("sprites.v2/cog"_asset != "sprites/cog"_asset); // a dot in a folder is not an extension
    CHECK("sprites.v2/cog.png"_asset == "sprites.v2/cog"_asset);
    CHECK(".hidden"_asset.value() == cogs::fnv1a64(".hidden")); // a leading dot is a name
    CHECK(".hidden"_asset != ""_asset);
    CHECK("fonts/.hidden.txt"_asset.value() == cogs::fnv1a64("fonts/.hidden"));
}

TEST_CASE("the default id is null and from_value round-trips") {
    CHECK(AssetId().is_null());
    CHECK(AssetId::from_value("sprites/cog"_asset.value()) == "sprites/cog"_asset);
    CHECK_FALSE(""_asset.is_null()); // the empty path hashes to the FNV offset basis, not 0
}
