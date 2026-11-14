#pragma once

#include "cogs/render/resources.h"

#include <cstdint>

namespace cogs::render {

enum class IndexFormat { Uint16, Uint32 };

// Records the draws of the frame between Renderer::begin_frame() and end_frame(); calls outside
// that are ignored. Get it from Renderer::pass().
class RenderPass {
  public:
    void set_pipeline(const Pipeline &pipeline);
    void set_bind_group(std::uint32_t group, const BindGroup &bind_group);
    void set_vertex_buffer(std::uint32_t slot, const Buffer &buffer, std::uint64_t offset = 0);
    void set_index_buffer(const Buffer &buffer, IndexFormat format, std::uint64_t offset = 0);
    void draw(std::uint32_t vertex_count, std::uint32_t instance_count = 1,
              std::uint32_t first_vertex = 0, std::uint32_t first_instance = 0);
    void draw_indexed(std::uint32_t index_count, std::uint32_t instance_count = 1,
                      std::uint32_t first_index = 0, std::int32_t base_vertex = 0,
                      std::uint32_t first_instance = 0);

#if COGS_DEBUG_HOST
    void *native_encoder() const; // debug-only (see Renderer::native_device): the frame's
                                  // WGPURenderPassEncoder, null outside a frame
#endif

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

} // namespace cogs::render
