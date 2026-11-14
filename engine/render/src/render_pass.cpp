#include "native.h"

#include <SDL3/SDL_log.h>

namespace cogs::render {

namespace {

WGPURenderPassEncoder frame_encoder(const RenderPass &pass) {
    auto *impl = NativeAccess::impl(pass);
    return impl != nullptr ? impl->encoder : nullptr;
}

// The frame's encoder, or null, having logged why, when there is no frame or what is set is empty.
template <typename Wrapper>
WGPURenderPassEncoder encoder_for(const RenderPass &pass, const Wrapper &wrapper,
                                  const char *what) {
    WGPURenderPassEncoder encoder = frame_encoder(pass);
    if (encoder != nullptr && !wrapper.valid()) {
        SDL_Log("cogs: renderer: ignored an empty %s", what);
        return nullptr;
    }
    return encoder;
}

} // namespace

void RenderPass::set_pipeline(const Pipeline &pipeline) {
    if (WGPURenderPassEncoder encoder = encoder_for(*this, pipeline, "pipeline")) {
        wgpuRenderPassEncoderSetPipeline(encoder, NativeAccess::impl(pipeline)->pipeline);
    }
}

void RenderPass::set_bind_group(std::uint32_t group, const BindGroup &bind_group) {
    if (WGPURenderPassEncoder encoder = encoder_for(*this, bind_group, "bind group")) {
        wgpuRenderPassEncoderSetBindGroup(encoder, group,
                                          NativeAccess::impl(bind_group)->bind_group, 0, nullptr);
    }
}

void RenderPass::set_vertex_buffer(std::uint32_t slot, const Buffer &buffer, std::uint64_t offset) {
    if (WGPURenderPassEncoder encoder = encoder_for(*this, buffer, "vertex buffer")) {
        wgpuRenderPassEncoderSetVertexBuffer(encoder, slot, NativeAccess::impl(buffer)->buffer,
                                             offset, WGPU_WHOLE_SIZE);
    }
}

void RenderPass::set_index_buffer(const Buffer &buffer, IndexFormat format, std::uint64_t offset) {
    if (WGPURenderPassEncoder encoder = encoder_for(*this, buffer, "index buffer")) {
        WGPUIndexFormat native_format =
            format == IndexFormat::Uint16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
        wgpuRenderPassEncoderSetIndexBuffer(encoder, NativeAccess::impl(buffer)->buffer,
                                            native_format, offset, WGPU_WHOLE_SIZE);
    }
}

void RenderPass::draw(std::uint32_t vertex_count, std::uint32_t instance_count,
                      std::uint32_t first_vertex, std::uint32_t first_instance) {
    if (WGPURenderPassEncoder encoder = frame_encoder(*this)) {
        wgpuRenderPassEncoderDraw(encoder, vertex_count, instance_count, first_vertex,
                                  first_instance);
        ++impl_->stats.draw_calls;
    }
}

void RenderPass::draw_indexed(std::uint32_t index_count, std::uint32_t instance_count,
                              std::uint32_t first_index, std::int32_t base_vertex,
                              std::uint32_t first_instance) {
    if (WGPURenderPassEncoder encoder = frame_encoder(*this)) {
        wgpuRenderPassEncoderDrawIndexed(encoder, index_count, instance_count, first_index,
                                         base_vertex, first_instance);
        ++impl_->stats.draw_calls;
    }
}

#if COGS_DEBUG_HOST
void *RenderPass::native_encoder() const { return impl_->encoder; }
#endif

} // namespace cogs::render
