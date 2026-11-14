#include <doctest/doctest.h>
#include <webgpu/webgpu.h>

TEST_CASE("wgpuCreateInstance returns an instance") {
    WGPUInstance instance = wgpuCreateInstance(nullptr);
    REQUIRE(instance != nullptr);
    wgpuInstanceRelease(instance);
}
