#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "cogs/core/memory.h"

int main(int argc, char **argv) {
    // as AppHost::init does, so tests see SDL's allocations in the core category
    if (!cogs::memory::install_sdl_allocator()) {
        return 1;
    }
    doctest::Context context(argc, argv);
    return context.run();
}
