#include "cogs/core/version.h"
#include "cogs/render/render.h"

#include <cstdio>

int main() {
    std::printf("Cogs playground %s (%s)\n", cogs::version(), cogs::render::backend_name());
    return 0;
}
