# Development tools (hot reload), only when COGS_DEV_TOOLS is on: never in release or web builds.
add_library(cogs_dev STATIC src/hot_reload.cpp)
target_include_directories(cogs_dev PUBLIC include)
target_link_libraries(cogs_dev PUBLIC cogs_game)
target_compile_definitions(cogs_dev PUBLIC COGS_DEV_TOOLS=1)
cogs_target_warnings(cogs_dev)
