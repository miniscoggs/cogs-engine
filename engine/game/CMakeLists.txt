# the runtime: script, natives, view and clock, with no window or GPU, so tests can link it alone
add_library(cogs_game STATIC src/game_runtime.cpp src/natives.cpp)
target_include_directories(cogs_game PUBLIC include PRIVATE src private)
cogs_add_declared_natives(cogs_game "${PROJECT_SOURCE_DIR}/packages/engine/src/native.d.ts" game)
target_link_libraries(cogs_game PUBLIC cogs_core cogs_input cogs_view cogs_assets cogs_audio
    cogs_script PRIVATE cogs_script_private cogs_storage)
cogs_target_warnings(cogs_game)

# what an optional runtime module needs to read its natives' arguments
add_library(cogs_game_private INTERFACE)
target_include_directories(cogs_game_private INTERFACE private)
target_link_libraries(cogs_game_private INTERFACE cogs_game cogs_lua)

# ScriptedApp: the runtime in a window, with the renderer and the debug overlay
add_library(cogs_game_app STATIC src/scripted_app.cpp)
target_link_libraries(cogs_game_app PUBLIC cogs_game cogs_render cogs_debug)
if(COGS_DEV_TOOLS)
    target_link_libraries(cogs_game_app PRIVATE cogs_dev) # hot reload, defines COGS_DEV_TOOLS
endif()
cogs_target_warnings(cogs_game_app)
