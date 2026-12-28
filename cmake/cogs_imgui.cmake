# Dear ImGui and ImPlot for engine/debug, compiled as one static library, cogs_imgui, with the
# SDL3 and WebGPU backends. Only included when COGS_DEBUG_HOST is ON, so a release build without it never
# downloads or compiles them.
set(COGS_IMGUI_TAG "v1.93.0")
set(COGS_IMGUI_SHA256 "f7bf6bc76e5d79d40d751096663e6c5d18daf08129dd52e7f7b09e4251c8eeee")
set(COGS_IMPLOT_TAG "v1.1")
set(COGS_IMPLOT_SHA256 "f13e1e111db2df1687e1568644429c2184eb5115867dc76bb0a8bd17a2e72ae8")

cogs_add_archive(imgui
    URL "https://github.com/ocornut/imgui/archive/refs/tags/${COGS_IMGUI_TAG}.tar.gz"
    SHA256 ${COGS_IMGUI_SHA256}
    DOWNLOAD_ONLY YES
)
cogs_add_archive(implot
    URL "https://github.com/epezent/implot/archive/refs/tags/${COGS_IMPLOT_TAG}.tar.gz"
    SHA256 ${COGS_IMPLOT_SHA256}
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
