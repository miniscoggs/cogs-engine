# A game with debug code of its own, none of which needs the write tools, so a diagnostic build has
# all but its dev command: tools/verify.py runs its console
# commands and presses the controls of its displays, and tools/tests/ui_shots.py pictures them.
cogs_add_scripted_app(debug_tools_app PROJECT ../fixtures/debug_tools/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp DEBUG_ENTRY src/debug/main.ts
    DISPLAY_ENTRY src/debug/main.ts)

# the same as a release build with debug = "flag" has it: off until started with --debug
if(COGS_DEBUG_HOST)
    cogs_add_scripted_app(debug_flag_app PROJECT ../fixtures/debug_tools/tsconfig.json
        ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp DEBUG_FLAG
        DEBUG_ENTRY src/debug/main.ts DISPLAY_ENTRY src/debug/main.ts)
endif()
