#pragma once

#include <webgpu/webgpu.h>

struct SDL_Window;

namespace cogs::render {

struct WindowSurface {
    WGPUSurface surface = nullptr;
    void *metal_view = nullptr; // macOS: the SDL_MetalView that owns the CAMetalLayer
};

// A surface for the window's platform handle; surface is null, having logged why, on failure.
WindowSurface create_window_surface(WGPUInstance instance, SDL_Window *window);
void destroy_window_surface(WindowSurface &window_surface);

} // namespace cogs::render
