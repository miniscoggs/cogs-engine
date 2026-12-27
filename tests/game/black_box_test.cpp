#include "cogs/game/black_box.h"
#include "cogs/game/game_runtime.h"
#include "cogs/storage/storage.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

using cogs::game::BlackBox;

namespace {

std::string joined(const BlackBox &box) {
    std::string text;
    for (std::string_view piece : box.pieces()) {
        text.append(piece);
    }
    return text;
}

} // namespace

TEST_CASE("the black box holds a real-time game's replay and last snapshot as text") {
    BlackBox box;
    CHECK_FALSE(box.complete());
    box.begin("7", 2, true);
    CHECK_FALSE(box.complete());
    box.set_snapshot("{\"x\":0}", 0, 0);
    CHECK(box.complete());
    CHECK(joined(box) == R"("replay":{"actions":[],"seed":7,"stateVersion":2,"ticks":0},)"
                         R"("snapshot":{"logLength":0,"state":{"x":0},"tick":0})");
    box.add_action("{\"a\":1}", false);
    box.set_ticks(30);
    box.set_snapshot("{\"x\":1}", 30, 1);
    box.add_action("{\"a\":2}", true);
    box.set_ticks(31);
    CHECK(joined(box) ==
          R"("replay":{"actions":[{"a":1},{"a":2}],"devOnly":true,"seed":7,"stateVersion":2,"ticks":31},)"
          R"("snapshot":{"logLength":1,"state":{"x":1},"tick":30})");
    CHECK(box.snapshot_state() == "{\"x\":1}");
}

TEST_CASE("the black box starts again, and leaves ticks out of a turn-based game") {
    BlackBox box;
    box.begin("7", 2, true);
    box.add_action("{\"a\":1}", true);
    box.set_snapshot("[]", 4, 1);
    box.begin("1.5", 3, false);
    CHECK_FALSE(box.complete());
    box.set_ticks(0);
    box.set_snapshot("{\"y\":2}", 0, 0);
    CHECK(joined(box) == R"("replay":{"actions":[],"seed":1.5,"stateVersion":3},)"
                         R"("snapshot":{"logLength":0,"state":{"y":2}})");
}

TEST_CASE("a black box's report has the checksum of its data and the hash of its snapshot") {
    BlackBox box;
    box.begin("7", 2, true);
    box.set_ticks(9);
    box.set_snapshot("{\"x\":0}", 5, 0);
    cogs::game::GameSetup setup;
    setup.id = "boxed";
    const std::vector<std::string> log = {"one", "two \"quoted\""};
    const std::string text = cogs::game::black_box_report(box, {setup, "test", "abc", nullptr, log, 60});
    constexpr std::string_view data_key = ",\"data\":";
    const std::size_t data_begin = text.find(data_key) + data_key.size();
    const std::string data = text.substr(data_begin, text.size() - data_begin - 1);
    const auto has = [&text](const std::string &part) { return text.find(part) != std::string::npos; };
    CHECK(has("{\"header\":{\"checksum\":\"" + cogs::storage::checksum(data) + "\""));
    CHECK(has("\"stateHash\":\"" + cogs::storage::checksum("{\"x\":0}") + "\",\"tick\":9}"));
    const std::string quoted_log = R"("log":["one","two \"quoted\""],"reason":"test","replay":)";
    CHECK(has(quoted_log)); // named, as MSVC cannot take this raw string inside a macro
    CHECK_FALSE(has("\"error\""));
}

TEST_CASE("a report is named by its UTC time and a number") {
    CHECK(cogs::game::report_name(1709251199, 2) == "reports/2024-02-29-235959-2.json");
    CHECK(cogs::game::report_name(0, 1) == "reports/1970-01-01-000000-1.json");
}
