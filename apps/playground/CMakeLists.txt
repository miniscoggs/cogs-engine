# the playground's scenes, a library so cogs_gpu_tests can draw them too
add_library(playground_scenes STATIC scene.cpp scenes/f1_smoke.cpp scenes/guide_shots.cpp)
target_include_directories(playground_scenes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(playground_scenes PUBLIC cogs_core cogs_input cogs_render cogs_audio
    cogs_assets)
cogs_target_warnings(playground_scenes)

add_executable(playground main.cpp)
target_link_libraries(playground PRIVATE playground_scenes cogs_debug)
cogs_link_debug(playground perf)
cogs_target_warnings(playground)
cogs_copy_runtime_dlls(playground)
cogs_preload_directory(playground "${PROJECT_SOURCE_DIR}/assets" /assets)
# where the playground mounts assets/: the source tree natively, the preloaded copy on web
if(EMSCRIPTEN)
    target_compile_definitions(playground PRIVATE COGS_PLAYGROUND_ASSETS_DIR="/assets")
else()
    target_compile_definitions(playground PRIVATE
        COGS_PLAYGROUND_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
endif()

if(EMSCRIPTEN)
    # emits playground.html beside playground.js and playground.wasm
    set_target_properties(playground PROPERTIES SUFFIX ".html")
    target_link_options(playground PRIVATE "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/shell.html")
    set_property(TARGET playground APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shell.html")
endif()
