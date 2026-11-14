#include "native.h"

#include <SDL3/SDL_log.h>

#include <atomic>

namespace cogs::render {

namespace {

constexpr std::uint32_t texture_bytes_per_texel = 4; // both TextureFormats are 8-bit RGBA

WGPUBufferUsage buffer_usage(BufferUsage usage) {
    switch (usage) {
    case BufferUsage::Vertex:
        return WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    case BufferUsage::Index:
        return WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst;
    case BufferUsage::Uniform:
        return WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    case BufferUsage::Storage:
        return WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
    }
    return WGPUBufferUsage_None;
}

WGPUTextureFormat texture_format(TextureFormat format) {
    return format == TextureFormat::Rgba8UnormSrgb ? WGPUTextureFormat_RGBA8UnormSrgb
                                                   : WGPUTextureFormat_RGBA8Unorm;
}

WGPUVertexFormat vertex_format(VertexFormat format) {
    switch (format) {
    case VertexFormat::Float32:
        return WGPUVertexFormat_Float32;
    case VertexFormat::Float32x2:
        return WGPUVertexFormat_Float32x2;
    case VertexFormat::Float32x3:
        return WGPUVertexFormat_Float32x3;
    case VertexFormat::Float32x4:
        return WGPUVertexFormat_Float32x4;
    case VertexFormat::Unorm8x4:
        return WGPUVertexFormat_Unorm8x4;
    case VertexFormat::Uint32:
        return WGPUVertexFormat_Uint32;
    }
    return WGPUVertexFormat_Float32;
}

WGPUShaderStage shader_stages(Visibility visibility) {
    switch (visibility) {
    case Visibility::Vertex:
        return WGPUShaderStage_Vertex;
    case Visibility::Fragment:
        return WGPUShaderStage_Fragment;
    case Visibility::VertexAndFragment:
        break;
    }
    return WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
}

WGPUBindGroupLayoutEntry layout_entry(const BindingLayout &binding) {
    WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    entry.binding = binding.binding;
    entry.visibility = shader_stages(binding.visibility);
    switch (binding.type) {
    case BindingType::UniformBuffer:
        entry.buffer.type = WGPUBufferBindingType_Uniform;
        break;
    case BindingType::ReadOnlyStorageBuffer:
        entry.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        break;
    case BindingType::Texture:
        entry.texture.sampleType = WGPUTextureSampleType_Float;
        entry.texture.viewDimension = WGPUTextureViewDimension_2D;
        break;
    case BindingType::Sampler:
        entry.sampler.type = WGPUSamplerBindingType_Filtering;
        break;
    }
    return entry;
}

// standard "over" blending for straight (not premultiplied) alpha
const WGPUBlendState alpha_blend = {
    {WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_OneMinusSrcAlpha},
    {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha},
};

const WGPUBlendState premultiplied_blend = {
    {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha},
    {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha},
};

const WGPUBlendState *blend_state(BlendMode mode) {
    switch (mode) {
    case BlendMode::Alpha:
        return &alpha_blend;
    case BlendMode::Premultiplied:
        return &premultiplied_blend;
    case BlendMode::Opaque:
        break;
    }
    return nullptr;
}

} // namespace

Buffer::Impl::~Impl() {
    wgpuBufferRelease(buffer);
    wgpuQueueRelease(queue);
}

Texture::Impl::~Impl() {
    wgpuTextureViewRelease(view);
    wgpuTextureRelease(texture);
    wgpuQueueRelease(queue);
}

Sampler::Impl::~Impl() { wgpuSamplerRelease(sampler); }

Shader::Impl::~Impl() { wgpuShaderModuleRelease(module); }

Pipeline::Impl::~Impl() {
    wgpuRenderPipelineRelease(pipeline);
    for (WGPUBindGroupLayout layout : bind_group_layouts) {
        wgpuBindGroupLayoutRelease(layout);
    }
}

BindGroup::Impl::~Impl() { wgpuBindGroupRelease(bind_group); }

Buffer Buffer::create(const Renderer &renderer, BufferUsage usage, std::uint64_t size,
                      std::string_view label) {
    DeviceContext context = device_context(renderer, "a buffer");
    if (context.device == nullptr) {
        return {};
    }
    WGPUBufferDescriptor descriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
    descriptor.label = to_string_view(label);
    descriptor.usage = buffer_usage(usage);
    descriptor.size = (size + 3) / 4 * 4;
    auto *impl = new Impl;
    impl->buffer = wgpuDeviceCreateBuffer(context.device, &descriptor);
    impl->queue = context.queue;
    wgpuQueueAddRef(impl->queue);
    impl->size = descriptor.size;
    return NativeAccess::wrap<Buffer>(impl);
}

std::uint64_t Buffer::size() const { return valid() ? impl_->size : 0; }

void Buffer::write(const void *data, std::uint64_t bytes, std::uint64_t offset) {
    if (valid()) {
        wgpuQueueWriteBuffer(impl_->queue, impl_->buffer, offset, data, bytes);
    }
}

Texture Texture::create(const Renderer &renderer, std::uint32_t width, std::uint32_t height,
                        TextureFormat format, std::string_view label) {
    DeviceContext context = device_context(renderer, "a texture");
    if (context.device == nullptr) {
        return {};
    }
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.label = to_string_view(label);
    descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    descriptor.size = {width, height, 1};
    descriptor.format = texture_format(format);
    auto *impl = new Impl;
    impl->texture = wgpuDeviceCreateTexture(context.device, &descriptor);
    impl->view = wgpuTextureCreateView(impl->texture, nullptr);
    impl->queue = context.queue;
    wgpuQueueAddRef(impl->queue);
    impl->width = width;
    impl->height = height;
    static std::atomic<std::uint64_t> next_serial{1};
    impl->serial = next_serial.fetch_add(1, std::memory_order_relaxed);
    return NativeAccess::wrap<Texture>(impl);
}

std::uint32_t Texture::width() const { return valid() ? impl_->width : 0; }

std::uint32_t Texture::height() const { return valid() ? impl_->height : 0; }

void Texture::write(const void *pixels, std::size_t bytes) {
    if (!valid()) {
        return;
    }
    std::uint32_t row_bytes = impl_->width * texture_bytes_per_texel;
    if (bytes != std::size_t{row_bytes} * impl_->height) {
        SDL_Log("cogs: renderer: a %ux%u texture write needs %zu bytes, not %zu", impl_->width,
                impl_->height, std::size_t{row_bytes} * impl_->height, bytes);
        return;
    }
    WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    destination.texture = impl_->texture;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = row_bytes;
    layout.rowsPerImage = impl_->height;
    WGPUExtent3D size = {impl_->width, impl_->height, 1};
    wgpuQueueWriteTexture(impl_->queue, &destination, pixels, bytes, &layout, &size);
}

Sampler Sampler::create(const Renderer &renderer, Filter filter, AddressMode address_mode) {
    DeviceContext context = device_context(renderer, "a sampler");
    if (context.device == nullptr) {
        return {};
    }
    WGPUAddressMode address =
        address_mode == AddressMode::Repeat ? WGPUAddressMode_Repeat : WGPUAddressMode_ClampToEdge;
    WGPUFilterMode filter_mode =
        filter == Filter::Nearest ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
    WGPUSamplerDescriptor descriptor = WGPU_SAMPLER_DESCRIPTOR_INIT;
    descriptor.addressModeU = address;
    descriptor.addressModeV = address;
    descriptor.addressModeW = address;
    descriptor.magFilter = filter_mode;
    descriptor.minFilter = filter_mode;
    descriptor.mipmapFilter =
        filter == Filter::Nearest ? WGPUMipmapFilterMode_Nearest : WGPUMipmapFilterMode_Linear;
    auto *impl = new Impl;
    impl->sampler = wgpuDeviceCreateSampler(context.device, &descriptor);
    return NativeAccess::wrap<Sampler>(impl);
}

Shader Shader::create(const Renderer &renderer, std::string_view wgsl, std::string_view label) {
    DeviceContext context = device_context(renderer, "a shader");
    if (context.device == nullptr) {
        return {};
    }
    WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
    source.code = to_string_view(wgsl);
    WGPUShaderModuleDescriptor descriptor = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    descriptor.nextInChain = &source.chain;
    descriptor.label = to_string_view(label);
    auto *impl = new Impl;
    impl->module = wgpuDeviceCreateShaderModule(context.device, &descriptor);
    return NativeAccess::wrap<Shader>(impl);
}

Pipeline Pipeline::create(const Renderer &renderer, const PipelineDesc &desc) {
    DeviceContext context = device_context(renderer, "a pipeline");
    if (context.device == nullptr) {
        return {};
    }
    if (desc.shader == nullptr || !desc.shader->valid()) {
        SDL_Log("cogs: renderer: a pipeline needs a shader");
        return {};
    }

    auto *impl = new Impl;
    for (const std::vector<BindingLayout> &group : desc.bind_groups) {
        std::vector<WGPUBindGroupLayoutEntry> entries;
        for (const BindingLayout &binding : group) {
            entries.push_back(layout_entry(binding));
        }
        WGPUBindGroupLayoutDescriptor layout = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        layout.entryCount = entries.size();
        layout.entries = entries.data();
        impl->bind_group_layouts.push_back(
            wgpuDeviceCreateBindGroupLayout(context.device, &layout));
    }
    WGPUPipelineLayoutDescriptor layout_descriptor = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    layout_descriptor.bindGroupLayoutCount = impl->bind_group_layouts.size();
    layout_descriptor.bindGroupLayouts = impl->bind_group_layouts.data();
    WGPUPipelineLayout pipeline_layout =
        wgpuDeviceCreatePipelineLayout(context.device, &layout_descriptor);

    std::vector<std::vector<WGPUVertexAttribute>> attributes(desc.vertex_buffers.size());
    std::vector<WGPUVertexBufferLayout> vertex_buffers;
    for (std::size_t slot = 0; slot < desc.vertex_buffers.size(); ++slot) {
        const VertexBufferLayout &buffer = desc.vertex_buffers[slot];
        for (const VertexAttribute &attribute : buffer.attributes) {
            WGPUVertexAttribute native = WGPU_VERTEX_ATTRIBUTE_INIT;
            native.format = vertex_format(attribute.format);
            native.offset = attribute.offset;
            native.shaderLocation = attribute.location;
            attributes[slot].push_back(native);
        }
        WGPUVertexBufferLayout layout = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        layout.stepMode =
            buffer.per_instance ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
        layout.arrayStride = buffer.stride;
        layout.attributeCount = attributes[slot].size();
        layout.attributes = attributes[slot].data();
        vertex_buffers.push_back(layout);
    }

    WGPUShaderModule module = NativeAccess::impl(*desc.shader)->module;
    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = context.target_format;
    target.blend = blend_state(desc.blend);
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    fragment.entryPoint = to_string_view(desc.fragment_entry);
    fragment.targetCount = 1;
    fragment.targets = &target;
    WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    descriptor.label = to_string_view(desc.label);
    descriptor.layout = pipeline_layout;
    descriptor.vertex.module = module;
    descriptor.vertex.entryPoint = to_string_view(desc.vertex_entry);
    descriptor.vertex.bufferCount = vertex_buffers.size();
    descriptor.vertex.buffers = vertex_buffers.data();
    descriptor.primitive.topology = WGPUPrimitiveTopology_TriangleList;
    descriptor.fragment = &fragment;
    impl->pipeline = wgpuDeviceCreateRenderPipeline(context.device, &descriptor);
    wgpuPipelineLayoutRelease(pipeline_layout); // the pipeline keeps its own reference
    return NativeAccess::wrap<Pipeline>(impl);
}

BindGroup BindGroup::create(const Renderer &renderer, const Pipeline &pipeline, std::uint32_t group,
                            const std::vector<BindGroupEntry> &entries) {
    DeviceContext context = device_context(renderer, "a bind group");
    if (context.device == nullptr) {
        return {};
    }
    const auto *pipeline_impl = NativeAccess::impl(pipeline);
    if (pipeline_impl == nullptr || group >= pipeline_impl->bind_group_layouts.size()) {
        SDL_Log("cogs: renderer: a bind group needs a pipeline that declares group %u", group);
        return {};
    }

    std::vector<WGPUBindGroupEntry> native_entries;
    for (const BindGroupEntry &entry : entries) {
        WGPUBindGroupEntry native = WGPU_BIND_GROUP_ENTRY_INIT;
        native.binding = entry.binding;
        if (entry.buffer != nullptr && entry.buffer->valid()) {
            native.buffer = NativeAccess::impl(*entry.buffer)->buffer;
        } else if (entry.texture != nullptr && entry.texture->valid()) {
            native.textureView = NativeAccess::impl(*entry.texture)->view;
        } else if (entry.sampler != nullptr && entry.sampler->valid()) {
            native.sampler = NativeAccess::impl(*entry.sampler)->sampler;
        } else {
            SDL_Log("cogs: renderer: bind group entry %u has no valid resource", entry.binding);
            return {};
        }
        native_entries.push_back(native);
    }
    WGPUBindGroupDescriptor descriptor = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    descriptor.layout = pipeline_impl->bind_group_layouts[group];
    descriptor.entryCount = native_entries.size();
    descriptor.entries = native_entries.data();
    auto *impl = new Impl;
    impl->bind_group = wgpuDeviceCreateBindGroup(context.device, &descriptor);
    return NativeAccess::wrap<BindGroup>(impl);
}

} // namespace cogs::render
