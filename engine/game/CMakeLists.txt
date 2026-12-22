# The functions packages/engine/src/native.d.ts declares in cogs_native, read from it whenever it
# changes, so a debug build can check them against the ones the runtime registers.
set(native_typings "${PROJECT_SOURCE_DIR}/packages/engine/src/native.d.ts")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${native_typings}")
file(STRINGS "${native_typings}" declared_lines REGEX "^[ ]+function [a-z_]+[<(]")
set(declared_natives "")
foreach(line IN LISTS declared_lines)
    string(REGEX REPLACE "^[ ]+function ([a-z_]+).*" "\\1" name "${line}")
    list(APPEND declared_natives "${name}")
endforeach()
list(REMOVE_DUPLICATES declared_natives)
list(SORT declared_natives)
set(declared_natives_text "")
foreach(name IN LISTS declared_natives)
    string(APPEND declared_natives_text "\"${name}\",\n")
endforeach()
set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(CONFIGURE OUTPUT "${generated_dir}/cogs/game/declared_natives.inc"
    CONTENT "// Generated from packages/engine/src/native.d.ts by engine/game/CMakeLists.txt.\n${declared_natives_text}")

# the runtime: script, natives, view and clock, with no window or GPU, so tests can link it alone
add_library(cogs_game STATIC src/game_runtime.cpp src/natives.cpp)
target_include_directories(cogs_game PUBLIC include PRIVATE src "${generated_dir}")
target_link_libraries(cogs_game PUBLIC cogs_core cogs_input cogs_view cogs_assets cogs_audio
    cogs_script PRIVATE cogs_script_private cogs_storage)
cogs_target_warnings(cogs_game)

# ScriptedApp: the runtime in a window, with the renderer and the debug overlay
add_library(cogs_game_app STATIC src/scripted_app.cpp)
target_link_libraries(cogs_game_app PUBLIC cogs_game cogs_render cogs_debug)
if(COGS_DEV_TOOLS)
    target_link_libraries(cogs_game_app PRIVATE cogs_dev) # hot reload, defines COGS_DEV_TOOLS
endif()
cogs_target_warnings(cogs_game_app)
