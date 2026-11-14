// Links against the emdawnwebgpu port without calling it: Node has no WebGPU to call into.
#include <webgpu/webgpu.h>

int main() {
    // volatile keeps the reference, so the link fails if the port's library is missing
    WGPUInstance (*volatile create_instance)(const WGPUInstanceDescriptor *) = &wgpuCreateInstance;
    return create_instance != nullptr ? 0 : 1;
}
