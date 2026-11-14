#include "surface_sdl.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_metal.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>

namespace cogs::render {

namespace {

WGPUSurface create_surface(WGPUInstance instance, WGPUChainedStruct &source) {
    WGPUSurfaceDescriptor descriptor = WGPU_SURFACE_DESCRIPTOR_INIT;
    descriptor.nextInChain = &source;
    return wgpuInstanceCreateSurface(instance, &descriptor);
}

} // namespace

WindowSurface create_window_surface(WGPUInstance instance, SDL_Window *window) {
    WindowSurface window_surface;
    [[maybe_unused]] SDL_PropertiesID properties = SDL_GetWindowProperties(window);
#if defined(_WIN32)
    WGPUSurfaceSourceWindowsHWND source = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
    source.hwnd = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    source.hinstance =
        SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER, nullptr);
    if (source.hwnd == nullptr) {
        SDL_Log("cogs: the window has no HWND");
        return window_surface;
    }
    window_surface.surface = create_surface(instance, source.chain);
#elif defined(__EMSCRIPTEN__)
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector source =
        WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    // SDL's canvas id is a CSS selector, "#canvas" unless the window was created with another
    source.selector = {
        SDL_GetStringProperty(properties, SDL_PROP_WINDOW_EMSCRIPTEN_CANVAS_ID_STRING, "#canvas"),
        WGPU_STRLEN};
    window_surface.surface = create_surface(instance, source.chain);
#elif defined(__APPLE__)
    window_surface.metal_view = SDL_Metal_CreateView(window);
    if (window_surface.metal_view == nullptr) {
        SDL_Log("cogs: SDL_Metal_CreateView failed: %s", SDL_GetError());
        return window_surface;
    }
    WGPUSurfaceSourceMetalLayer source = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
    source.layer = SDL_Metal_GetLayer(window_surface.metal_view);
    window_surface.surface = create_surface(instance, source.chain);
#else
    (void)instance;
    (void)window;
    SDL_Log("cogs: no WebGPU surface for this platform");
#endif
    if (window_surface.surface == nullptr) {
        SDL_Log("cogs: could not create a WebGPU surface for the window");
    }
    return window_surface;
}

void destroy_window_surface(WindowSurface &window_surface) {
    if (window_surface.surface != nullptr) {
        wgpuSurfaceRelease(window_surface.surface);
    }
    if (window_surface.metal_view != nullptr) {
        SDL_Metal_DestroyView(window_surface.metal_view);
    }
    window_surface = {};
}

} // namespace cogs::render
