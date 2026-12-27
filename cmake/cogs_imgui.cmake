# Dear ImGui and ImPlot for engine/debug, compiled as one static library, cogs_imgui, with the
# SDL3 and WebGPU backends. Only included when COGS_DEBUG_HOST is ON, so a release build without it never
# downloads or compiles them.
set(COGS_IMGUI_TAG "v1.93.0")
set(COGS_IMPLOT_TAG "v1.1")

CPMAddPackage(
    NAME imgui
    GITHUB_REPOSITORY ocornut/imgui
    GIT_TAG ${COGS_IMGUI_TAG}
    DOWNLOAD_ONLY YES
)
CPMAddPackage(
    NAME implot
    GITHUB_REPOSITORY epezent/implot
    GIT_TAG ${COGS_IMPLOT_TAG}
    DOWNLOAD_ONLY YES
)

add_library(cogs_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_wgpu.cpp"
    "${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
    "${implot_SOURCE_DIR}/implot.cpp"
    "${implot_SOURCE_DIR}/implot_items.cpp"
)
target_include_directories(cogs_imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends" "${imgui_SOURCE_DIR}/misc/cpp" "${implot_SOURCE_DIR}")
# the WebGPU backend's flavour: Dawn natively, and emdawnwebgpu (Dawn's own port) on web
target_compile_definitions(cogs_imgui PUBLIC IMGUI_IMPL_WEBGPU_BACKEND_DAWN
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(cogs_imgui PUBLIC SDL3::SDL3 cogs::webgpu)
if(APPLE)
    # on macOS the WebGPU backend includes Cocoa headers, so it must compile as Objective-C++
    set_source_files_properties("${imgui_SOURCE_DIR}/backends/imgui_impl_wgpu.cpp"
        PROPERTIES COMPILE_OPTIONS "-x;objective-c++")
    target_link_libraries(cogs_imgui PRIVATE "-framework Cocoa" "-framework QuartzCore")
endif()
