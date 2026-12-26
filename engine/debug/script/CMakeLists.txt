# The script bridge: what debug code written in TypeScript calls.
add_library(cogs_debug_script STATIC src/imgui_natives.cpp src/script_bridge.cpp
    src/script_commands.cpp src/script_definitions.cpp src/script_displays.cpp)
target_include_directories(cogs_debug_script PUBLIC include)
target_link_libraries(cogs_debug_script PUBLIC cogs_debug cogs_game
    PRIVATE cogs_game_private cogs_imgui cogs_script_private cogs_input)
cogs_add_declared_natives(cogs_debug_script
    "${COGS_ENGINE_ROOT}/packages/engine/src/debug/native.d.ts" debug)
target_compile_features(cogs_debug_script PUBLIC cxx_std_20)
cogs_target_warnings(cogs_debug_script)
