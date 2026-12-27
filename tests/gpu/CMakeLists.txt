# GPU tests run natively on Windows only for F1; on web the link test proves webgpu.h links
if(WIN32)
    add_executable(cogs_gpu_tests ../main.cpp box_test.cpp clear_test.cpp device_test.cpp
        instance_test.cpp message_screen_test.cpp scripted_view_test.cpp sprite_test.cpp text_test.cpp texture_test.cpp
        triangle_test.cpp ui_layout_test.cpp view_test.cpp)
    target_link_libraries(cogs_gpu_tests PRIVATE cogs_render cogs_assets cogs_ui cogs_view cogs_game
        cogs::webgpu doctest::doctest dxgi)
    # the scripted app fixture bundle cogs_tests builds
    add_dependencies(cogs_gpu_tests cogs_tests_scripts_scripted_app)
    cogs_add_scripts(cogs_gpu_tests PROJECT ../fixtures/ui_layout/tsconfig.json OUTPUT_NAME ui_layout)
    target_compile_definitions(cogs_gpu_tests PRIVATE
        COGS_TEST_SCRIPTED_APP_DIR="${CMAKE_BINARY_DIR}/scripts/scripted_app"
        COGS_TEST_UI_LAYOUT_DIR="${CMAKE_BINARY_DIR}/scripts/ui_layout")
    target_compile_definitions(cogs_gpu_tests PRIVATE
        COGS_PROJECT_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
        COGS_ENGINE_ASSETS_DIR="${COGS_ENGINE_ROOT}/packages/engine/assets"
        COGS_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")
    if(TARGET playground_scenes) # the playground's own scene, drawn as its smoke run does
        target_sources(cogs_gpu_tests PRIVATE smoke_scene_test.cpp)
        target_link_libraries(cogs_gpu_tests PRIVATE playground_scenes)
    endif()
    if(COGS_DEBUG_DISPLAYS) # the C++ displays, and the host's tests, which show one
        target_sources(cogs_gpu_tests PRIVATE displays_test.cpp overlay_test.cpp)
        target_link_libraries(cogs_gpu_tests PRIVATE cogs_debug_assets cogs_debug_perf
            cogs_debug_view cogs_imgui)
    endif()
    if(COGS_DEBUG_HOST) # displays written in TypeScript
        target_sources(cogs_gpu_tests PRIVATE script_displays_test.cpp)
        target_link_libraries(cogs_gpu_tests PRIVATE cogs_debug_script cogs_imgui)
        cogs_add_scripts(cogs_gpu_tests PROJECT ../fixtures/debug_tools/tsconfig.json
            OUTPUT_NAME debug_displays ENTRY src/debug/main.ts)
        target_compile_definitions(cogs_gpu_tests PRIVATE
            COGS_TEST_DEBUG_DISPLAYS_DIR="${CMAKE_BINARY_DIR}/scripts/debug_displays")
    endif()
    if(COGS_DEBUG_WRITE_TOOLS)
        target_sources(cogs_gpu_tests PRIVATE time_tools_test.cpp)
        target_link_libraries(cogs_gpu_tests PRIVATE cogs_debug_tools)
    endif()
    cogs_target_warnings(cogs_gpu_tests)
    cogs_copy_runtime_dlls(cogs_gpu_tests)
    add_test(NAME cogs_gpu_tests COMMAND cogs_gpu_tests)
    set_tests_properties(cogs_gpu_tests PROPERTIES LABELS gpu)
elseif(EMSCRIPTEN)
    add_executable(cogs_webgpu_link_test web_link_test.cpp)
    target_link_libraries(cogs_webgpu_link_test PRIVATE cogs::webgpu)
    cogs_target_warnings(cogs_webgpu_link_test)
    add_test(NAME cogs_webgpu_link_test COMMAND cogs_webgpu_link_test)
endif()
