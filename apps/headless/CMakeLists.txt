# The headless runner: scripts with no window, GPU or audio, for tests and replays.
add_executable(cogs_headless main.cpp)
target_link_libraries(cogs_headless PRIVATE cogs_script_private cogs_core)
cogs_target_warnings(cogs_headless)
cogs_copy_runtime_dlls(cogs_headless)

if(EMSCRIPTEN)
    # runs under Node, reading bundles from the real file system, and exits with main's code
    target_link_options(cogs_headless PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1 -sENVIRONMENT=node)
endif()
