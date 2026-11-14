add_library(cogs_assets STATIC src/vfs.cpp)
target_include_directories(cogs_assets PUBLIC include)
target_link_libraries(cogs_assets PUBLIC cogs_core)
if(NOT EMSCRIPTEN)
    # the reader threads; web reads inline, since its build has no pthreads
    find_package(Threads REQUIRED)
    target_link_libraries(cogs_assets PRIVATE Threads::Threads)
endif()
cogs_target_warnings(cogs_assets)
