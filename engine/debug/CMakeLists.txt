# With COGS_DEBUG_HOST OFF, cogs_debug is only the header, whose DebugHost does nothing, so call
# sites stay the same and no ImGui is built or linked.
if(COGS_DEBUG_HOST)
    add_library(cogs_debug STATIC src/commands.cpp src/console_state.cpp src/console_window.cpp
        src/debug_host.cpp src/host_commands.cpp)
    target_include_directories(cogs_debug PUBLIC include)
    # the recorded exception to the render rule: ImGui's WebGPU backend needs webgpu.h here
    target_link_libraries(cogs_debug PUBLIC cogs_core cogs_render cogs_storage
        PRIVATE cogs_imgui cogs_json cogs::webgpu)
    target_compile_features(cogs_debug PUBLIC cxx_std_20)
    cogs_target_warnings(cogs_debug)

    foreach(display IN LISTS COGS_DEBUG_DISPLAYS)
        if(display STREQUAL "script") # the bridge, through which a game adds displays of its own
            add_subdirectory(script)
        else()
            add_subdirectory(displays/${display})
        endif()
    endforeach()
    if(COGS_DEBUG_WRITE_TOOLS)
        add_subdirectory(tools)
    endif()
else()
    add_library(cogs_debug INTERFACE)
    target_include_directories(cogs_debug INTERFACE include)
    target_compile_features(cogs_debug INTERFACE cxx_std_20)
    target_link_libraries(cogs_debug INTERFACE cogs_core cogs_render)
endif()
