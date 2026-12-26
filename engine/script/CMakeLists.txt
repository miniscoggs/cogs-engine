add_library(cogs_script STATIC src/script_host.cpp src/source_map.cpp)
target_include_directories(cogs_script PUBLIC include PRIVATE private)
target_link_libraries(cogs_script PUBLIC cogs_core PRIVATE cogs_sol cogs_json)
target_compile_features(cogs_script PUBLIC cxx_std_20)
cogs_target_warnings(cogs_script)

# the Lua state behind a host, for engine/game, the headless runner and the tests to bind natives
add_library(cogs_script_private INTERFACE)
target_compile_features(cogs_script_private INTERFACE cxx_std_20)
target_include_directories(cogs_script_private INTERFACE private)
target_link_libraries(cogs_script_private INTERFACE cogs_script cogs_sol)
