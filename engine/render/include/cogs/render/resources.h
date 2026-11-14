#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace cogs::render {

class Renderer;
struct NativeAccess; // engine/render's own way to the WebGPU objects the wrappers hide

namespace detail {
// a function-pointer deleter, so wrappers need no special members where Impl is incomplete
template <typename Impl> using NativePtr = std::unique_ptr<Impl, void (*)(Impl *)>;
} // namespace detail

// Every wrapper below is move-only and empty (valid() is false) when default-constructed or when
// create() failed, having logged why. create() needs a Ready renderer. A failure WebGPU only
// reports later, eg WGSL that does not compile, is a device error: Renderer::error_count().

enum class BufferUsage { Vertex, Index, Uniform, Storage };

// GPU memory the CPU fills through the queue.
class Buffer {
  public:
    // size is rounded up to a multiple of 4, as queue writes need
    static Buffer create(const Renderer &renderer, BufferUsage usage, std::uint64_t size,
                         std::string_view label = {});

    bool valid() const { return impl_ != nullptr; }
    std::uint64_t size() const;
    // bytes and offset must be multiples of 4
    void write(const void *data, std::uint64_t bytes, std::uint64_t offset = 0);

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

enum class TextureFormat { Rgba8Unorm, Rgba8UnormSrgb };

// A 2D image that shaders sample.
class Texture {
  public:
    static Texture create(const Renderer &renderer, std::uint32_t width, std::uint32_t height,
                          TextureFormat format = TextureFormat::Rgba8Unorm,
                          std::string_view label = {});

    bool valid() const { return impl_ != nullptr; }
    std::uint32_t width() const;
    std::uint32_t height() const;
    // replaces every texel from width * height * 4 bytes, top row first
    void write(const void *pixels, std::size_t bytes);

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

enum class Filter { Nearest, Linear };
enum class AddressMode { ClampToEdge, Repeat };

class Sampler {
  public:
    static Sampler create(const Renderer &renderer, Filter filter = Filter::Linear,
                          AddressMode address_mode = AddressMode::ClampToEdge);

    bool valid() const { return impl_ != nullptr; }

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

// A compiled WGSL module, eg cogs::shaders::triangle from the generated shaders.h.
class Shader {
  public:
    static Shader create(const Renderer &renderer, std::string_view wgsl,
                         std::string_view label = {});

    bool valid() const { return impl_ != nullptr; }

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

enum class VertexFormat { Float32, Float32x2, Float32x3, Float32x4, Unorm8x4, Uint32 };

struct VertexAttribute {
    VertexFormat format;
    std::uint32_t offset;   // bytes from the start of the vertex
    std::uint32_t location; // the shader's @location
};

struct VertexBufferLayout {
    std::uint32_t stride = 0; // bytes per vertex
    std::vector<VertexAttribute> attributes;
    bool per_instance = false; // advance once per instance rather than per vertex
};

enum class BindingType { UniformBuffer, ReadOnlyStorageBuffer, Texture, Sampler };
enum class Visibility { Vertex, Fragment, VertexAndFragment };

struct BindingLayout {
    BindingLayout(std::uint32_t binding, BindingType type,
                  Visibility visibility = Visibility::VertexAndFragment)
        : binding(binding), type(type), visibility(visibility) {}

    std::uint32_t binding; // the shader's @binding
    BindingType type;
    Visibility visibility;
};

// Alpha is for straight-alpha colours, Premultiplied for colours already multiplied by their alpha
enum class BlendMode { Opaque, Alpha, Premultiplied };

struct PipelineDesc {
    const Shader *shader = nullptr;
    std::string_view vertex_entry = "vs_main";
    std::string_view fragment_entry = "fs_main";
    std::vector<VertexBufferLayout> vertex_buffers;      // index = vertex buffer slot
    std::vector<std::vector<BindingLayout>> bind_groups; // index = @group
    BlendMode blend = BlendMode::Opaque;
    std::string_view label;
};

// Draws triangle lists into the renderer's frame target, so it is made for that target's format.
class Pipeline {
  public:
    static Pipeline create(const Renderer &renderer, const PipelineDesc &desc);

    bool valid() const { return impl_ != nullptr; }

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

// One resource for one binding of a bind group; it must outlive the BindGroup's creation only.
struct BindGroupEntry {
    BindGroupEntry(std::uint32_t binding, const Buffer &buffer)
        : binding(binding), buffer(&buffer) {}
    BindGroupEntry(std::uint32_t binding, const Texture &texture)
        : binding(binding), texture(&texture) {}
    BindGroupEntry(std::uint32_t binding, const Sampler &sampler)
        : binding(binding), sampler(&sampler) {}

    std::uint32_t binding;
    const Buffer *buffer = nullptr; // the whole buffer
    const Texture *texture = nullptr;
    const Sampler *sampler = nullptr;
};

// The resources for one @group of a pipeline, laid out as that pipeline's desc declared it.
class BindGroup {
  public:
    static BindGroup create(const Renderer &renderer, const Pipeline &pipeline, std::uint32_t group,
                            const std::vector<BindGroupEntry> &entries);

    bool valid() const { return impl_ != nullptr; }

  private:
    friend struct NativeAccess;
    struct Impl;
    detail::NativePtr<Impl> impl_{nullptr, nullptr};
};

} // namespace cogs::render
