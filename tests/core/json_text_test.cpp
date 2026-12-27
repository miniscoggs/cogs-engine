#include "cogs/core/json_text.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>

TEST_CASE("a JSON string is written as serialisePlain writes it, so that checksums agree") {
    CHECK(cogs::json_string("plain") == "\"plain\"");
    // named, as MSVC cannot take these raw strings inside a macro
    const std::string quotes = R"("a \"b\" \\c")";
    const std::string lines = R"("1\n2\r3\t4")";
    const std::string controls = R"("\u0001\u0008\u007f")";
    CHECK(cogs::json_string("a \"b\" \\c") == quotes);
    CHECK(cogs::json_string("1\n2\r3\t4") == lines);
    CHECK(cogs::json_string("\x01\b\x7f") == controls);
    CHECK(cogs::json_string("\xc3\xa9") == "\"\xc3\xa9\"");
}
