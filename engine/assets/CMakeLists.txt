add_library(cogs_assets STATIC src/assets.cpp src/renderer_texture_loader.cpp src/vfs.cpp)
target_include_directories(cogs_assets PUBLIC include)
# cogs_render for its headers; only renderer_texture_loader.cpp calls into it, so a program that
# never uses that loader links no WebGPU code
target_link_libraries(cogs_assets PUBLIC cogs_core cogs_render PRIVATE cogs_stb)
if(NOT EMSCRIPTEN)
    # the reader and decoder threads; web reads and decodes inline, since its build has no pthreads
    find_package(Threads REQUIRED)
    target_link_libraries(cogs_assets PRIVATE Threads::Threads)
endif()
cogs_target_warnings(cogs_assets)
