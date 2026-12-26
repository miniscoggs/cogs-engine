add_library(cogs_render STATIC src/capture.cpp src/message_screen.cpp src/render.cpp
    src/render_pass.cpp src/renderer.cpp src/resources.cpp src/sprite_batch.cpp src/sprite_list.cpp src/surface_sdl.cpp src/text.cpp)
target_include_directories(cogs_render PUBLIC include)
# private so that webgpu.h stays inside engine/render
target_link_libraries(cogs_render PUBLIC cogs_core PRIVATE cogs::webgpu cogs_stb cogs_json)
if(WIN32)
    target_sources(cogs_render PRIVATE src/software_adapter_win32.cpp)
    target_link_libraries(cogs_render PRIVATE dxgi)
endif()
target_compile_features(cogs_render PUBLIC cxx_std_20)
cogs_target_warnings(cogs_render)
# the engine's WGSL, as cogs::shaders in the generated "shaders.h"
cogs_add_shaders(cogs_render DIR "${COGS_ENGINE_ROOT}/shaders")
# 1 or 0: guards the debug-only native accessors, and picks engine/debug's real or no-op DebugHost
target_compile_definitions(cogs_render PUBLIC COGS_DEBUG_HOST=$<BOOL:${COGS_DEBUG_HOST}>)
