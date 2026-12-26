# The write tools: debug code that may change a running game.
add_library(cogs_debug_tools STATIC src/time_tools.cpp src/tools.cpp)
target_include_directories(cogs_debug_tools PUBLIC include)
target_link_libraries(cogs_debug_tools PUBLIC cogs_debug cogs_game PRIVATE cogs_game_private)
cogs_add_declared_natives(cogs_debug_tools
    "${COGS_ENGINE_ROOT}/packages/engine/src/debug/tools/native.d.ts" debug_tools)
target_compile_features(cogs_debug_tools PUBLIC cxx_std_20)
cogs_target_warnings(cogs_debug_tools)
