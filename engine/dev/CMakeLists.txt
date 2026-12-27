# Development tools, only when COGS_DEV_TOOLS is on: never in an optimised build.
add_library(cogs_dev STATIC src/dev_tools.cpp src/replay.cpp src/resume.cpp)
if(NOT EMSCRIPTEN) # a page has no files to watch
    target_sources(cogs_dev PRIVATE src/hot_reload.cpp)
else() # the page's test hooks, for every app with these tools
    set(page_hooks "${CMAKE_CURRENT_SOURCE_DIR}/web/page_pre.js")
    target_link_options(cogs_dev INTERFACE "--pre-js=${page_hooks}")
    set_property(TARGET cogs_dev APPEND PROPERTY INTERFACE_LINK_DEPENDS "${page_hooks}")
endif()
target_include_directories(cogs_dev PUBLIC include)
target_link_libraries(cogs_dev PUBLIC cogs_game cogs_debug PRIVATE cogs_game_private
    cogs_json cogs_storage)
cogs_add_declared_natives(cogs_dev
    "${COGS_ENGINE_ROOT}/packages/engine/src/debug/dev/native.d.ts" dev)
target_compile_features(cogs_dev PUBLIC cxx_std_20)
cogs_target_warnings(cogs_dev)
