add_library(cogs_assets STATIC src/assets.cpp src/renderer_texture_loader.cpp src/vfs.cpp)
target_include_directories(cogs_assets PUBLIC include)
# cogs_render and cogs_audio for their asset types; only renderer_texture_loader.cpp calls into
# cogs_render, so a program that never uses that loader links no WebGPU code
target_link_libraries(cogs_assets PUBLIC cogs_core cogs_render cogs_audio PRIVATE cogs_stb)
if(NOT EMSCRIPTEN)
    # the reader and decoder threads; web reads and decodes inline, since its build has no pthreads
    find_package(Threads REQUIRED)
    target_link_libraries(cogs_assets PRIVATE Threads::Threads)
endif()
target_compile_features(cogs_assets PUBLIC cxx_std_20)
cogs_target_warnings(cogs_assets)
