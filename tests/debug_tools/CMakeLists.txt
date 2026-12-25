# A game with debug code of its own, bundled in a debug build only: tools/verify.py runs its console
# commands and presses the controls of its displays, and tools/tests/ui_shots.py pictures them.
cogs_add_scripted_app(debug_tools_app PROJECT ../fixtures/debug_tools/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp DEBUG_ENTRY src/debug/main.ts)
