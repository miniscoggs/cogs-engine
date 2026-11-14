#include "cogs/core/version.h"

#include <cstdio>

int main() {
    std::printf("Cogs playground %s\n", cogs::version());
    return 0;
}
