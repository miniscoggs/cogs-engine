# A game that throws on request: tools/verify.py checks how the engine recovers from each error.
cogs_add_scripted_app(errors PROJECT ../fixtures/errors/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp MODULES ui)
