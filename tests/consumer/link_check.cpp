#include <cstdio>
#include <string_view>

#include "cogs/core/version.h"

#ifndef COGS_APP_DEBUG_PERF
#error "cogs_link_debug linked nothing"
#endif

int main() {
    constexpr std::string_view prefix = "Cogs";
    static_assert(prefix.starts_with('C')); // C++20, which only the engine's targets ask for
    std::puts(cogs::version());
    return 0;
}
