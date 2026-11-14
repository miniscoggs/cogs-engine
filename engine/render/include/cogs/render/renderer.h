#pragma once

#include "cogs/render/capture.h"
#include "cogs/render/render_pass.h"

#include <cstdint>
#include <memory>
#include <string>

struct SDL_Window;

namespace cogs::render {

struct Color {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double a = 1.0;
};

struct RenderOptions {
    bool software = false; // a CPU adapter (WARP on D3D12) instead of the GPU
    bool capture = false;  // keep window frames readable by capture(); offscreen always is
    Color clear_color;
};

// What one frame drew, counted between begin_frame() and end_frame().
struct FrameStats {
    std::uint32_t draw_calls = 0;
    std::uint32_t sprites = 0; // instances SpriteBatch drew
};

enum class RendererState {
    Uninitialised,
    Pending, // the adapter or device request has not completed yet (web, across frames)
    Ready,
    Failed,
};

// Owns the WebGPU device and the frame target: a window's surface, or an offscreen texture.
// Each frame is begin_frame(), drawing through pass(), end_frame(). Resources (resources.h) are
// created from a Ready renderer. Call shutdown() before the window is destroyed, eg from
// App::quit(); resources still alive then stop working but are safe to destroy later.
class Renderer {
  public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    // Both return false only on an immediate failure. Native completes the adapter and device
    // requests before returning; on web they complete over later begin_frame() calls.
    bool init(SDL_Window *window, const RenderOptions &options);
    bool init_offscreen(std::uint32_t width, std::uint32_t height, const RenderOptions &options);
    void shutdown();

    RendererState state() const;

    // false when no frame can be drawn this iteration (device pending, zero size, surface being
    // reconfigured); skip end_frame() then
    bool begin_frame();
    void end_frame();
    RenderPass &pass(); // records the current frame's draws

    void resize(std::uint32_t width, std::uint32_t height); // in pixels
    std::uint32_t width() const;
    std::uint32_t height() const;
    void set_clear_color(const Color &color);

    // The last frame end_frame() submitted; empty when capture is off or nothing was drawn.
    // Native only: on web the readback cannot complete without returning to the browser.
    Image capture();

    // WebGPU validation, out-of-memory and internal errors since init, each logged as it came
    std::uint64_t error_count() const;

    // the last frame end_frame() submitted; zero before the first
    const FrameStats &frame_stats() const;

    // eg "NVIDIA GeForce RTX 3070 (D3D12)"; empty until the adapter has been found
    const std::string &adapter_name() const;

#if COGS_DEBUG_HOST
    // Debug-only, for engine/debug's ImGui backend (the one module besides this one allowed
    // webgpu.h): the WGPUDevice and the frame's WGPUTextureFormat, typed loosely so webgpu.h stays
    // out of this header. Null and 0 unless Ready.
    struct NativeDevice {
        void *device = nullptr;
        std::uint32_t target_format = 0;
    };
    NativeDevice native_device() const;
#endif

  private:
    friend struct NativeAccess;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cogs::render
