#include <doctest/doctest.h>
#include <webgpu/webgpu.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <dxgi1_4.h>

namespace {

// Layout of dawn::native::d3d::RequestAdapterOptionsLUID, which webgpu.h names but does not define.
struct AdapterLuidOptions {
    WGPUChainedStruct chain;
    LUID adapter_luid;
};

struct Request {
    bool finished = false;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
};

void on_adapter(WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView, void *request,
                void *) {
    static_cast<Request *>(request)->finished = true;
    static_cast<Request *>(request)->adapter = adapter;
}

void on_device(WGPURequestDeviceStatus, WGPUDevice device, WGPUStringView, void *request, void *) {
    static_cast<Request *>(request)->finished = true;
    static_cast<Request *>(request)->device = device;
}

bool software_adapter_luid(LUID &luid) {
    IDXGIFactory4 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        return false;
    }
    IDXGIAdapter *warp_adapter = nullptr;
    DXGI_ADAPTER_DESC description = {};
    bool found = SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp_adapter))) &&
                 SUCCEEDED(warp_adapter->GetDesc(&description));
    if (warp_adapter != nullptr) {
        warp_adapter->Release();
    }
    factory->Release();
    luid = description.AdapterLuid;
    return found;
}

void wait_for(WGPUInstance instance, Request &request) {
    const int max_polls = 1000;
    for (int poll = 0; poll < max_polls && !request.finished; ++poll) {
        wgpuInstanceProcessEvents(instance);
    }
    request.finished = false;
}

} // namespace

// forceFallbackAdapter finds nothing on D3D12 (Dawn's fallback is SwiftShader on Vulkan), so the
// software adapter, WARP, is asked for by LUID.
TEST_CASE("the software adapter gives a device") {
    WGPUInstance instance = wgpuCreateInstance(nullptr);
    REQUIRE(instance != nullptr);
    AdapterLuidOptions luid_options = {{nullptr, WGPUSType_RequestAdapterOptionsLUID}, {}};
    REQUIRE(software_adapter_luid(luid_options.adapter_luid));
    Request request;

    WGPURequestAdapterOptions adapter_options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    adapter_options.backendType = WGPUBackendType_D3D12;
    adapter_options.nextInChain = &luid_options.chain;
    WGPURequestAdapterCallbackInfo adapter_callback = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    adapter_callback.mode = WGPUCallbackMode_AllowProcessEvents;
    adapter_callback.callback = on_adapter;
    adapter_callback.userdata1 = &request;
    wgpuInstanceRequestAdapter(instance, &adapter_options, adapter_callback);
    wait_for(instance, request);
    REQUIRE(request.adapter != nullptr);
    WGPUAdapterInfo adapter_info = WGPU_ADAPTER_INFO_INIT;
    REQUIRE(wgpuAdapterGetInfo(request.adapter, &adapter_info) == WGPUStatus_Success);
    CHECK(adapter_info.adapterType == WGPUAdapterType_CPU);
    wgpuAdapterInfoFreeMembers(adapter_info);

    // creating a device is where Dawn loads its shader compiler DLL
    WGPURequestDeviceCallbackInfo device_callback = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    device_callback.mode = WGPUCallbackMode_AllowProcessEvents;
    device_callback.callback = on_device;
    device_callback.userdata1 = &request;
    wgpuAdapterRequestDevice(request.adapter, nullptr, device_callback);
    wait_for(instance, request);
    CHECK(request.device != nullptr);

    if (request.device != nullptr) {
        wgpuDeviceRelease(request.device);
    }
    wgpuAdapterRelease(request.adapter);
    wgpuInstanceRelease(instance);
}
