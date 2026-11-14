#pragma once

#include <cstdint>

namespace cogs::render {

// The LUID of D3D12's software rasteriser, WARP; Windows only. Dawn's own fallback adapter is
// SwiftShader on Vulkan, which this build leaves out, so WARP is requested by LUID instead.
bool find_warp_adapter_luid(std::uint32_t &low_part, std::int32_t &high_part);

} // namespace cogs::render
