#include "software_adapter.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <dxgi1_4.h>

namespace cogs::render {

bool find_warp_adapter_luid(std::uint32_t &low_part, std::int32_t &high_part) {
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
    low_part = description.AdapterLuid.LowPart;
    high_part = description.AdapterLuid.HighPart;
    return found;
}

} // namespace cogs::render
