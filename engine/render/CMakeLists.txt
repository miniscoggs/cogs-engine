add_library(cogs_render STATIC src/render.cpp)
target_include_directories(cogs_render PUBLIC include)
# private so that webgpu.h stays inside engine/render
target_link_libraries(cogs_render PUBLIC cogs_core PRIVATE cogs::webgpu)
cogs_target_warnings(cogs_render)
