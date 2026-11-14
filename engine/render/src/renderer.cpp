#include "cogs/render/renderer.h"

#include "native.h"
#include "surface_sdl.h"
#if defined(_WIN32)
#include "software_adapter.h"
#endif

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_video.h>

#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <utility>

namespace cogs::render {

namespace {

constexpr std::uint32_t bytes_per_pixel = 4;
constexpr std::uint32_t copy_row_alignment = 256; // a texture-to-buffer copy's bytesPerRow
constexpr auto native_wait_limit = std::chrono::seconds(10);

#if defined(_WIN32)
// Layout of dawn::native::d3d::RequestAdapterOptionsLUID, which webgpu.h names but does not define
struct AdapterLuidOptions {
    WGPUChainedStruct chain;
    std::uint32_t luid_low_part;
    std::int32_t luid_high_part;
};
#endif

template <typename Handle> void release(Handle &handle, void (*release_function)(Handle)) {
    if (handle != nullptr) {
        release_function(handle);
        handle = nullptr;
    }
}

std::string to_string(WGPUStringView view) {
    if (view.data == nullptr) {
        return {};
    }
    return view.length == WGPU_STRLEN ? std::string(view.data)
                                      : std::string(view.data, view.length);
}

const char *backend_name(WGPUBackendType type) {
    switch (type) {
    case WGPUBackendType_WebGPU:
        return "WebGPU";
    case WGPUBackendType_D3D11:
        return "D3D11";
    case WGPUBackendType_D3D12:
        return "D3D12";
    case WGPUBackendType_Metal:
        return "Metal";
    case WGPUBackendType_Vulkan:
        return "Vulkan";
    case WGPUBackendType_OpenGL:
    case WGPUBackendType_OpenGLES:
        return "OpenGL";
    default:
        return "unknown";
    }
}

const char *adapter_type_name(WGPUAdapterType type) {
    switch (type) {
    case WGPUAdapterType_DiscreteGPU:
        return "discrete GPU";
    case WGPUAdapterType_IntegratedGPU:
        return "integrated GPU";
    case WGPUAdapterType_CPU:
        return "CPU";
    default:
        return "unknown type";
    }
}

std::uint32_t aligned_row_bytes(std::uint32_t width) {
    std::uint32_t row_bytes = width * bytes_per_pixel;
    return (row_bytes + copy_row_alignment - 1) / copy_row_alignment * copy_row_alignment;
}

bool can_read_back(WGPUTextureFormat format) {
    return format == WGPUTextureFormat_RGBA8Unorm || format == WGPUTextureFormat_BGRA8Unorm;
}

} // namespace

struct Renderer::Impl {
    RenderOptions options;
    RendererState state = RendererState::Uninitialised;
    bool offscreen = false;
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    WGPUInstance instance = nullptr;
    WindowSurface window_surface;
    bool surface_configured = false;
    bool adapter_answered = false;
    bool device_requested = false;
    bool device_answered = false;
    std::string request_message; // why the last adapter or device request failed
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_Undefined;

    // offscreen, or a window frame to capture, renders here first; a window frame is then copied
    // to the surface texture
    WGPUTexture frame_target = nullptr;
    WGPUTextureView frame_target_view = nullptr;
    bool capture_enabled = false;
    WGPUBuffer readback = nullptr;
    bool readback_holds_frame = false;

    // the frame between begin_frame() and end_frame()
    WGPUTexture surface_texture = nullptr;
    WGPUTextureView surface_view = nullptr;
    WGPUCommandEncoder encoder = nullptr;
    WGPURenderPassEncoder pass = nullptr;
    RenderPass frame_pass = NativeAccess::make<RenderPass>();

    std::uint64_t error_count = 0;
    FrameStats last_frame_stats;
    std::string adapter_name;

    bool uses_frame_target() const { return offscreen || capture_enabled; }

    bool fail(const char *reason) {
        SDL_Log("cogs: renderer: %s", reason);
        state = RendererState::Failed;
        return false;
    }

    bool start(const RenderOptions &start_options, SDL_Window *window) {
        options = start_options;
        state = RendererState::Pending;
        instance = wgpuCreateInstance(nullptr);
        if (instance == nullptr) {
            return fail("wgpuCreateInstance failed");
        }
        if (window != nullptr) {
            window_surface = create_window_surface(instance, window);
            if (window_surface.surface == nullptr) {
                return fail("no surface for the window");
            }
        }

        WGPURequestAdapterOptions adapter_options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
        adapter_options.compatibleSurface = window_surface.surface;
#if defined(_WIN32)
        AdapterLuidOptions luid_options = {{nullptr, WGPUSType_RequestAdapterOptionsLUID}, 0, 0};
        if (options.software) {
            if (!find_warp_adapter_luid(luid_options.luid_low_part, luid_options.luid_high_part)) {
                return fail("no WARP adapter for software rendering");
            }
            adapter_options.backendType = WGPUBackendType_D3D12;
            adapter_options.nextInChain = &luid_options.chain;
        }
#else
        adapter_options.forceFallbackAdapter = options.software;
#endif
        WGPURequestAdapterCallbackInfo callback = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
        callback.mode = WGPUCallbackMode_AllowProcessEvents;
        callback.callback = on_adapter;
        callback.userdata1 = this;
        wgpuInstanceRequestAdapter(instance, &adapter_options, callback);
#if defined(__EMSCRIPTEN__)
        return true; // the browser answers once control returns to it; begin_frame() polls
#else
        if (!wait_native([this] { return state != RendererState::Pending; })) {
            return fail("the adapter and device requests did not complete");
        }
        return state == RendererState::Ready;
#endif
    }

    // Native only: a browser cannot answer until this returns to it.
    template <typename Done> bool wait_native(Done done) {
        auto deadline = std::chrono::steady_clock::now() + native_wait_limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) {
                return false;
            }
            advance();
            std::this_thread::yield();
        }
        return true;
    }

    // Runs ready callbacks, then moves set-up on when a request has been answered.
    void advance() {
        if (instance == nullptr) {
            return;
        }
        wgpuInstanceProcessEvents(instance);
        if (state != RendererState::Pending) {
            return;
        }
        if (adapter_answered && !device_requested) {
            if (adapter == nullptr) {
                SDL_Log("cogs: renderer: %s", request_message.c_str());
                fail(options.software ? "no software adapter" : "no WebGPU adapter");
                return;
            }
            log_adapter();
            request_device();
        }
        if (device_answered) {
            if (device == nullptr) {
                SDL_Log("cogs: renderer: %s", request_message.c_str());
                fail("no WebGPU device");
                return;
            }
            finish_setup();
        }
    }

    void log_adapter() {
        WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
        if (wgpuAdapterGetInfo(adapter, &info) != WGPUStatus_Success) {
            return;
        }
        SDL_Log("cogs: adapter '%s' (%s), %s, %s backend", to_string(info.device).c_str(),
                to_string(info.description).c_str(), adapter_type_name(info.adapterType),
                backend_name(info.backendType));
        adapter_name = to_string(info.device);
        if (adapter_name.empty()) { // browsers may hide the device name
            adapter_name = to_string(info.description);
        }
        adapter_name.append(" (").append(backend_name(info.backendType)).append(")");
        wgpuAdapterInfoFreeMembers(info);
    }

    void request_device() {
        device_requested = true;
        WGPUDeviceDescriptor descriptor = WGPU_DEVICE_DESCRIPTOR_INIT;
        descriptor.label = {"cogs device", WGPU_STRLEN};
        descriptor.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowProcessEvents;
        descriptor.deviceLostCallbackInfo.callback = on_device_lost;
        descriptor.deviceLostCallbackInfo.userdata1 = this;
        descriptor.uncapturedErrorCallbackInfo.callback = on_uncaptured_error;
        descriptor.uncapturedErrorCallbackInfo.userdata1 = this;
        WGPURequestDeviceCallbackInfo callback = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
        callback.mode = WGPUCallbackMode_AllowProcessEvents;
        callback.callback = on_device;
        callback.userdata1 = this;
        wgpuAdapterRequestDevice(adapter, &descriptor, callback);
    }

    void finish_setup() {
        queue = wgpuDeviceGetQueue(device);
        WGPULimits limits = WGPU_LIMITS_INIT;
        if (wgpuDeviceGetLimits(device, &limits) == WGPUStatus_Success) {
            SDL_Log("cogs: limits: 2D texture %u, bind groups %u, vertex buffers %u, uniform "
                    "binding %llu, storage binding %llu, buffer %llu",
                    limits.maxTextureDimension2D, limits.maxBindGroups, limits.maxVertexBuffers,
                    static_cast<unsigned long long>(limits.maxUniformBufferBindingSize),
                    static_cast<unsigned long long>(limits.maxStorageBufferBindingSize),
                    static_cast<unsigned long long>(limits.maxBufferSize));
        }

        bool can_copy_to_surface = true;
        if (window_surface.surface != nullptr) {
            WGPUSurfaceCapabilities capabilities = WGPU_SURFACE_CAPABILITIES_INIT;
            if (wgpuSurfaceGetCapabilities(window_surface.surface, adapter, &capabilities) !=
                    WGPUStatus_Success ||
                capabilities.formatCount == 0) {
                fail("the surface reports no formats");
                return;
            }
            format = capabilities.formats[0]; // the preferred one
            can_copy_to_surface = (capabilities.usages & WGPUTextureUsage_CopyDst) != 0;
            wgpuSurfaceCapabilitiesFreeMembers(capabilities);
        } else {
            format = WGPUTextureFormat_RGBA8Unorm;
        }

        capture_enabled = offscreen || options.capture;
#if defined(__EMSCRIPTEN__)
        capture_enabled = false;
#endif
        if (capture_enabled && (!can_copy_to_surface || !can_read_back(format))) {
            SDL_Log("cogs: renderer: capture is not supported for this surface");
            capture_enabled = false;
        }
        state = RendererState::Ready;
        configure_target();
    }

    void release_frame_target() {
        release(frame_target_view, wgpuTextureViewRelease);
        release(frame_target, wgpuTextureRelease);
        release(readback, wgpuBufferRelease);
        readback_holds_frame = false;
    }

    // Sizes the surface, frame target and readback buffer to width x height.
    void configure_target() {
        release_frame_target();
        if (width == 0 || height == 0) {
            return; // eg minimised; begin_frame() skips frames until a resize
        }
        if (window_surface.surface != nullptr) {
            WGPUSurfaceConfiguration configuration = WGPU_SURFACE_CONFIGURATION_INIT;
            configuration.device = device;
            configuration.format = format;
            configuration.usage =
                WGPUTextureUsage_RenderAttachment |
                (capture_enabled ? WGPUTextureUsage_CopyDst : WGPUTextureUsage_None);
            configuration.width = width;
            configuration.height = height;
            configuration.presentMode = WGPUPresentMode_Fifo; // vsync, which also paces the loop
            wgpuSurfaceConfigure(window_surface.surface, &configuration);
            surface_configured = true;
        }
        if (uses_frame_target()) {
            WGPUTextureDescriptor texture = WGPU_TEXTURE_DESCRIPTOR_INIT;
            texture.label = {"cogs frame target", WGPU_STRLEN};
            texture.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
            texture.size = {width, height, 1};
            texture.format = format;
            frame_target = wgpuDeviceCreateTexture(device, &texture);
            frame_target_view = wgpuTextureCreateView(frame_target, nullptr);
        }
        if (capture_enabled) {
            WGPUBufferDescriptor buffer = WGPU_BUFFER_DESCRIPTOR_INIT;
            buffer.label = {"cogs capture readback", WGPU_STRLEN};
            buffer.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
            buffer.size = std::uint64_t{aligned_row_bytes(width)} * height;
            readback = wgpuDeviceCreateBuffer(device, &buffer);
        }
    }

    // Takes the window's next texture; false, after reconfiguring when that helps, if there is
    // none.
    bool acquire_surface_texture() {
        WGPUSurfaceTexture next = WGPU_SURFACE_TEXTURE_INIT;
        wgpuSurfaceGetCurrentTexture(window_surface.surface, &next);
        switch (next.status) {
        case WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal:
        case WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal:
            surface_texture = next.texture;
            return true;
        case WGPUSurfaceGetCurrentTextureStatus_Timeout:
        case WGPUSurfaceGetCurrentTextureStatus_Outdated:
        case WGPUSurfaceGetCurrentTextureStatus_Lost:
            release(next.texture, wgpuTextureRelease);
            configure_target(); // eg the window changed size before the resize event arrived
            return false;
        default:
            release(next.texture, wgpuTextureRelease);
            return fail("could not get the window's next texture");
        }
    }

    void end_frame() {
        NativeAccess::impl(frame_pass)->encoder = nullptr;
        last_frame_stats = NativeAccess::impl(frame_pass)->stats;
        wgpuRenderPassEncoderEnd(pass);
        release(pass, wgpuRenderPassEncoderRelease);
        WGPUExtent3D size = {width, height, 1};
        WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        source.texture = frame_target;
        if (frame_target != nullptr && surface_texture != nullptr) {
            WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            destination.texture = surface_texture;
            wgpuCommandEncoderCopyTextureToTexture(encoder, &source, &destination, &size);
        }
        if (capture_enabled) {
            WGPUTexelCopyBufferInfo destination = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
            destination.buffer = readback;
            destination.layout.bytesPerRow = aligned_row_bytes(width);
            destination.layout.rowsPerImage = height;
            wgpuCommandEncoderCopyTextureToBuffer(encoder, &source, &destination, &size);
        }
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
        release(encoder, wgpuCommandEncoderRelease);
        wgpuQueueSubmit(queue, 1, &commands);
        release(commands, wgpuCommandBufferRelease);
        if (surface_texture != nullptr) {
#if !defined(__EMSCRIPTEN__)
            wgpuSurfacePresent(window_surface.surface); // the browser presents on its own
#endif
            release(surface_view, wgpuTextureViewRelease);
            release(surface_texture, wgpuTextureRelease);
        }
        readback_holds_frame = capture_enabled;
    }

    Image read_back() {
        struct MapResult {
            bool answered = false;
            WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
            std::string message;
        } map_result;
        std::uint32_t row_bytes = aligned_row_bytes(width);
        std::size_t buffer_bytes = std::size_t{row_bytes} * height;
        WGPUBufferMapCallbackInfo callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        callback.mode = WGPUCallbackMode_AllowProcessEvents;
        callback.callback = [](WGPUMapAsyncStatus status, WGPUStringView message, void *result,
                               void *) {
            auto &answer = *static_cast<MapResult *>(result);
            answer.answered = true;
            answer.status = status;
            answer.message = to_string(message);
        };
        callback.userdata1 = &map_result;
        wgpuBufferMapAsync(readback, WGPUMapMode_Read, 0, buffer_bytes, callback);
        if (!wait_native([&map_result] { return map_result.answered; }) ||
            map_result.status != WGPUMapAsyncStatus_Success) {
            SDL_Log("cogs: renderer: reading the frame back failed: %s",
                    map_result.message.c_str());
            return {};
        }

        const auto *mapped = static_cast<const std::uint8_t *>(
            wgpuBufferGetConstMappedRange(readback, 0, buffer_bytes));
        Image image;
        image.width = width;
        image.height = height;
        std::uint32_t image_row_bytes = width * bytes_per_pixel;
        image.pixels.resize(std::size_t{image_row_bytes} * height);
        for (std::uint32_t row = 0; row < height; ++row) {
            std::memcpy(&image.pixels[std::size_t{row} * image_row_bytes],
                        mapped + std::size_t{row} * row_bytes, image_row_bytes);
        }
        wgpuBufferUnmap(readback);
        if (format == WGPUTextureFormat_BGRA8Unorm) {
            for (std::size_t pixel = 0; pixel < image.pixels.size(); pixel += bytes_per_pixel) {
                std::swap(image.pixels[pixel], image.pixels[pixel + 2]);
            }
        }
        return image;
    }

    void release_all() {
        NativeAccess::impl(frame_pass)->encoder = nullptr;
        release(pass, wgpuRenderPassEncoderRelease);
        release(encoder, wgpuCommandEncoderRelease);
        release(surface_view, wgpuTextureViewRelease);
        release(surface_texture, wgpuTextureRelease);
        release_frame_target();
        if (surface_configured) {
            wgpuSurfaceUnconfigure(window_surface.surface);
        }
        destroy_window_surface(window_surface);
        release(queue, wgpuQueueRelease);
        if (device != nullptr) {
            // resources the app still holds keep the device alive; destroyed, it reports nothing
            // more to this Impl, and the events flush its lost callback while this still exists
            wgpuDeviceDestroy(device);
            wgpuInstanceProcessEvents(instance);
        }
        release(device, wgpuDeviceRelease);
        release(adapter, wgpuAdapterRelease);
        release(instance, wgpuInstanceRelease); // runs any callback still pending, as cancelled
    }

    static void on_adapter(WGPURequestAdapterStatus, WGPUAdapter answer, WGPUStringView message,
                           void *renderer, void *) {
        auto &impl = *static_cast<Impl *>(renderer);
        impl.adapter_answered = true;
        impl.adapter = answer;
        impl.request_message = to_string(message);
    }

    static void on_device(WGPURequestDeviceStatus, WGPUDevice answer, WGPUStringView message,
                          void *renderer, void *) {
        auto &impl = *static_cast<Impl *>(renderer);
        impl.device_answered = true;
        impl.device = answer;
        impl.request_message = to_string(message);
    }

    static void on_device_lost(const WGPUDevice *, WGPUDeviceLostReason reason,
                               WGPUStringView message, void *renderer, void *) {
        if (reason == WGPUDeviceLostReason_Destroyed ||
            reason == WGPUDeviceLostReason_CallbackCancelled) {
            return; // our own shutdown
        }
        SDL_Log("cogs: renderer: device lost: %s", to_string(message).c_str());
        static_cast<Impl *>(renderer)->state = RendererState::Failed;
    }

    static void on_uncaptured_error(const WGPUDevice *, WGPUErrorType type, WGPUStringView message,
                                    void *renderer, void *) {
        ++static_cast<Impl *>(renderer)->error_count;
        const char *kind = type == WGPUErrorType_Validation    ? "validation"
                           : type == WGPUErrorType_OutOfMemory ? "out-of-memory"
                                                               : "internal";
        SDL_Log("cogs: WebGPU %s error: %s", kind, to_string(message).c_str());
    }
};

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {}

Renderer::~Renderer() { shutdown(); }

bool Renderer::init(SDL_Window *window, const RenderOptions &options) {
    shutdown();
    int width = 0;
    int height = 0;
    if (window == nullptr || !SDL_GetWindowSizeInPixels(window, &width, &height)) {
        return impl_->fail("init needs a window");
    }
    // the window's pixels, not AppConfig's size: on web the canvas's CSS box decides
    impl_->width = static_cast<std::uint32_t>(width);
    impl_->height = static_cast<std::uint32_t>(height);
    return impl_->start(options, window);
}

bool Renderer::init_offscreen(std::uint32_t width, std::uint32_t height,
                              const RenderOptions &options) {
    shutdown();
    if (width == 0 || height == 0) {
        return impl_->fail("an offscreen target needs a size");
    }
    impl_->offscreen = true;
    impl_->width = width;
    impl_->height = height;
    return impl_->start(options, nullptr);
}

void Renderer::shutdown() {
    impl_->release_all();
    impl_ = std::make_unique<Impl>();
}

RendererState Renderer::state() const { return impl_->state; }

bool Renderer::begin_frame() {
    Impl &impl = *impl_;
    impl.advance();
    if (impl.state != RendererState::Ready || impl.width == 0 || impl.height == 0) {
        return false;
    }
    WGPUTextureView target = impl.frame_target_view;
    if (impl.window_surface.surface != nullptr) {
        if (!impl.acquire_surface_texture()) {
            return false;
        }
        if (target == nullptr) {
            impl.surface_view = wgpuTextureCreateView(impl.surface_texture, nullptr);
            target = impl.surface_view;
        }
    }
    impl.encoder = wgpuDeviceCreateCommandEncoder(impl.device, nullptr);
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = target;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    const Color &clear = impl.options.clear_color;
    color.clearValue = {clear.r, clear.g, clear.b, clear.a};
    WGPURenderPassDescriptor pass = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    impl.pass = wgpuCommandEncoderBeginRenderPass(impl.encoder, &pass);
    auto &frame = *NativeAccess::impl(impl.frame_pass);
    frame.encoder = impl.pass;
    ++frame.frame;
    frame.stats = {};
    return true;
}

void Renderer::end_frame() {
    if (impl_->pass != nullptr) {
        impl_->end_frame();
    }
}

RenderPass &Renderer::pass() { return impl_->frame_pass; }

void Renderer::resize(std::uint32_t width, std::uint32_t height) {
    Impl &impl = *impl_;
    if (width == impl.width && height == impl.height) {
        return;
    }
    impl.width = width;
    impl.height = height;
    if (impl.state == RendererState::Ready) {
        impl.configure_target();
    }
}

std::uint32_t Renderer::width() const { return impl_->width; }

std::uint32_t Renderer::height() const { return impl_->height; }

void Renderer::set_clear_color(const Color &color) { impl_->options.clear_color = color; }

Image Renderer::capture() {
#if defined(__EMSCRIPTEN__)
    SDL_Log("cogs: renderer: capture needs a native build");
    return {};
#else
    return impl_->readback_holds_frame ? impl_->read_back() : Image{};
#endif
}

std::uint64_t Renderer::error_count() const { return impl_->error_count; }

const FrameStats &Renderer::frame_stats() const { return impl_->last_frame_stats; }

const std::string &Renderer::adapter_name() const { return impl_->adapter_name; }

#if COGS_DEBUG_HOST
Renderer::NativeDevice Renderer::native_device() const {
    if (impl_->state != RendererState::Ready) {
        return {};
    }
    return {impl_->device, static_cast<std::uint32_t>(impl_->format)};
}
#endif

DeviceContext device_context(const Renderer &renderer, const char *creating) {
    const auto &impl = *NativeAccess::impl(renderer);
    if (impl.state != RendererState::Ready) {
        SDL_Log("cogs: renderer: cannot create %s before the renderer is ready", creating);
        return {};
    }
    return {impl.device, impl.queue, impl.format};
}

} // namespace cogs::render
