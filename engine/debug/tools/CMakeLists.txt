# The write tools: debug code that may change a running game.
add_library(cogs_debug_tools STATIC src/tools.cpp)
target_include_directories(cogs_debug_tools PUBLIC include)
target_link_libraries(cogs_debug_tools PUBLIC cogs_debug cogs_game)
cogs_target_warnings(cogs_debug_tools)
