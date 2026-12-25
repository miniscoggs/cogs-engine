# Development tools, only when COGS_DEV_TOOLS is on: never in a release build.
add_library(cogs_dev STATIC src/dev_tools.cpp)
if(NOT EMSCRIPTEN) # a page has no files to watch
    target_sources(cogs_dev PRIVATE src/hot_reload.cpp)
endif()
target_include_directories(cogs_dev PUBLIC include)
target_link_libraries(cogs_dev PUBLIC cogs_game cogs_debug)
cogs_target_warnings(cogs_dev)
