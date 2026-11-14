#pragma once

// The WebGPU objects behind the public render wrappers; only engine/render includes this.

#include "cogs/render/render_pass.h"
#include "cogs/render/renderer.h"
#include "cogs/render/resources.h"

#include <webgpu/webgpu.h>

#include <cstdint>
#include <string_view>
#include <vector>

namespace cogs::render {

struct Buffer::Impl {
    WGPUBuffer buffer = nullptr;
    WGPUQueue queue = nullptr;
    std::uint64_t size = 0;
    ~Impl();
};

struct Texture::Impl {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
    WGPUQueue queue = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint64_t serial = 0; // unique per created texture, so a cache keyed by it never goes stale
    ~Impl();
};

struct Sampler::Impl {
    WGPUSampler sampler = nullptr;
    ~Impl();
};

struct Shader::Impl {
    WGPUShaderModule module = nullptr;
    ~Impl();
};

struct Pipeline::Impl {
    WGPURenderPipeline pipeline = nullptr;
    std::vector<WGPUBindGroupLayout> bind_group_layouts; // index = @group
    ~Impl();
};

struct BindGroup::Impl {
    WGPUBindGroup bind_group = nullptr;
    ~Impl();
};

struct RenderPass::Impl {
    WGPURenderPassEncoder encoder = nullptr; // owned by the Renderer; null outside a frame
    std::uint64_t frame = 0;                 // begin_frame() calls that started a frame
    FrameStats stats;                        // of the frame being recorded
};

struct NativeAccess {
    template <typename Wrapper> static typename Wrapper::Impl *impl(const Wrapper &wrapper) {
        return wrapper.impl_.get();
    }

    // takes ownership of impl, which must come from new
    template <typename Wrapper> static Wrapper wrap(typename Wrapper::Impl *impl) {
        Wrapper wrapper;
        wrapper.impl_ = {impl, [](typename Wrapper::Impl *owned) { delete owned; }};
        return wrapper;
    }

    template <typename Wrapper> static Wrapper make() {
        return wrap<Wrapper>(new typename Wrapper::Impl);
    }
};

// What resource creation needs from the renderer; device is null, having logged why, unless the
// renderer is Ready.
struct DeviceContext {
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    WGPUTextureFormat target_format = WGPUTextureFormat_Undefined;
};
DeviceContext device_context(const Renderer &renderer, const char *creating);

inline WGPUStringView to_string_view(std::string_view text) { return {text.data(), text.size()}; }

} // namespace cogs::render
