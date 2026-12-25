# The write tools: debug code that may change a running game.
add_library(cogs_debug_tools STATIC src/time_tools.cpp src/tools.cpp)
target_include_directories(cogs_debug_tools PUBLIC include)
target_link_libraries(cogs_debug_tools PUBLIC cogs_debug cogs_game PRIVATE cogs_game_private)
cogs_add_declared_natives(cogs_debug_tools
    "${PROJECT_SOURCE_DIR}/packages/engine/src/debug/tools/native.d.ts" debug_tools)
cogs_target_warnings(cogs_debug_tools)
