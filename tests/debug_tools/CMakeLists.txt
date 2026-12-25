# A game with debug code of its own, bundled in a debug build only: tools/verify.py runs its console
# commands.
cogs_add_scripted_app(debug_tools_app PROJECT ../fixtures/debug_tools/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp DEBUG_ENTRY src/debug/main.ts)
