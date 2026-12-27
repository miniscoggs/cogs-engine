# the runtime: script, natives, view and clock, with no window or GPU, so tests can link it alone
add_library(cogs_game STATIC src/black_box.cpp src/crash_record.cpp src/game_runtime.cpp src/natives.cpp)
target_include_directories(cogs_game PUBLIC include PRIVATE src private)
target_compile_definitions(cogs_game PRIVATE COGS_CONFIGURATION="$<LOWER_CASE:$<CONFIG>>")
cogs_add_declared_natives(cogs_game "${COGS_ENGINE_ROOT}/packages/engine/src/native.d.ts" game)
target_link_libraries(cogs_game PUBLIC cogs_core cogs_input cogs_view cogs_assets cogs_audio
    cogs_script PRIVATE cogs_json cogs_script_private cogs_storage)
target_compile_features(cogs_game PUBLIC cxx_std_20)
cogs_target_warnings(cogs_game)

# what an optional runtime module needs to read its natives' arguments
add_library(cogs_game_private INTERFACE)
target_compile_features(cogs_game_private INTERFACE cxx_std_20)
target_include_directories(cogs_game_private INTERFACE private)
target_link_libraries(cogs_game_private INTERFACE cogs_game cogs_lua)

# ScriptedApp: the runtime in a window, with the renderer and the debug overlay
add_library(cogs_game_app STATIC src/scripted_app.cpp)
target_link_libraries(cogs_game_app PUBLIC cogs_game cogs_render cogs_debug)
target_compile_features(cogs_game_app PUBLIC cxx_std_20)
cogs_target_warnings(cogs_game_app)
