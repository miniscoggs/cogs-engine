configure_file(src/version.cpp.in generated/version.cpp @ONLY)
add_library(cogs_core STATIC src/app.cpp src/arena.cpp src/command_line.cpp src/crash_handler.cpp src/game_clock.cpp
    src/input_script.cpp src/json_text.cpp src/log_tail.cpp src/memory.cpp src/slot_map.cpp src/time.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/generated/version.cpp")
target_include_directories(cogs_core PUBLIC include)
# public because app_main.h, included by every executable, includes SDL's headers, and app.h
# hands apps an input frame
target_link_libraries(cogs_core PUBLIC SDL3::SDL3 cogs_input)
target_compile_features(cogs_core PUBLIC cxx_std_20)
cogs_target_warnings(cogs_core)

# a debugger or the error panel serves better while developing, and only these have been written
if(NOT COGS_PROFILE STREQUAL "development" AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Darwin"))
    target_compile_definitions(cogs_core PRIVATE COGS_CRASH_HANDLER)
endif()

if(EMSCRIPTEN)
    # Emscripten's default heap is a fixed 16 MB whose malloc aborts when full; Allocator returns null
    target_link_options(cogs_core PUBLIC -sALLOW_MEMORY_GROWTH=1)
endif()
