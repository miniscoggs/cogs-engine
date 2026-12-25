# The script bridge: what debug code written in TypeScript will call.
add_library(cogs_debug_script STATIC src/script_bridge.cpp)
target_include_directories(cogs_debug_script PUBLIC include)
target_link_libraries(cogs_debug_script PUBLIC cogs_debug cogs_game)
cogs_target_warnings(cogs_debug_script)
